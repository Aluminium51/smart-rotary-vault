// Smart Rotary Vault V2 - ESP32-S3 cloud gateway.
//
// STM32 --UART--> ESP32 --HTTPS--> Firebase Realtime Database --> web dashboard
//
// Uplink:   $ST status  -> PUT   vaults/<id>/status        (on change + every 10 s)
//           $EV events  -> POST  vaults/<id>/events
// Downlink: GET vaults/<id>/commands?status=pending (every 2 s)
//           -> PATCH acknowledged -> $CMD to STM32 -> $ACK -> PATCH executed/rejected
// Code change: codes are read from deviceSecrets/<vault>/<cmd> (device-only),
//           sent to the STM32 (which checks the current code), then DELETED.
//           They are never printed.
//
// The gateway signs in as a DEVICE user (email/password) and only has the
// permissions given by the database Security Rules. It never decides anything
// about the lock: it forwards requests and reports the STM32's answers.
//
// UART protocol: Version_1/UART_PROTOCOL.md. Cloud contract: Version_2/README.md.

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <time.h>

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Copy include/secrets.example.h to include/secrets.h and fill in your values"
#endif
#include "root_ca.h"

// ---------------------------------------------------------------- settings
static constexpr int kLinkTxPin = 17;  // -> STM32 PA10
static constexpr int kLinkRxPin = 18;  // <- STM32 PA9
static constexpr uint32_t kLinkBaud = 115200;
static constexpr size_t kMaxLine = 96;
static constexpr size_t kCmdIdMax = 24;

static constexpr uint32_t kLinkTimeoutMs = 12000;      // STM32 heartbeat is 5 s
static constexpr uint32_t kAckTimeoutMs = 5000;        // STM32 answer to $CMD
static constexpr uint32_t kCommandPollMs = 2000;
static constexpr uint32_t kStatusHeartbeatMs = 10000;  // web marks offline after 30 s
static constexpr uint32_t kWifiRetryMs = 15000;
static constexpr uint32_t kAuthRetryMs = 30000;
static constexpr uint32_t kTokenRefreshMarginMs = 5UL * 60UL * 1000UL;
static constexpr uint16_t kHttpTimeoutMs = 8000;
static constexpr time_t kValidEpochAfter = 1700000000;  // NTP not synced before this
static constexpr size_t kEventQueueSize = 16;

static HardwareSerial Link(1);
static WiFiClientSecure tlsDb;    // kept open to the RTDB host (keep-alive)
static WiFiClientSecure tlsAuth;  // Google identity endpoints

// ---------------------------------------------------------------- state
struct DeviceStatus {
  bool valid = false;
  char state[12] = "UNKNOWN";
  int failed = 0;
  int alarm = 0;
  int silenced = 0;
  int entry = 0;
  long remaining = 0;
};
static DeviceStatus dev;

// Live dial (owner decision 2026-12-01: shown on the web). Latest value only.
static int dialPos = 0;
static char dialDir[5] = "IDLE";
static bool dialDirty = false;
static uint32_t lastDialPutMs = 0;
// Vibration graph: the latest non-zero $VB batch (quiet batches are not sent;
// the web draws gaps as zero).
static constexpr size_t kVibMaxSamples = 8;
static int vibThreshold = 3;
static int vibWindowMs = 500;
static int vibPeriodMs = 250;
static uint8_t vibSamples[kVibMaxSamples];
static size_t vibCount = 0;
static bool vibDirty = false;

static constexpr uint32_t kDialMinIntervalMs = 150;
static constexpr uint32_t kDialQuietMs = 1500;  // "turning" until the dial has been still this long
static uint32_t lastDialChangeMs = 0;
static bool linkUp = false;
static uint32_t lastRxMs = 0;
static bool statusDirty = true;
static uint32_t lastStatusPutMs = 0;

static char eventQueue[kEventQueueSize][33];
static size_t eventHead = 0;
static size_t eventCount = 0;

struct ActiveCommand {
  bool active = false;
  char id[kCmdIdMax + 1] = "";
  char kind[10] = "";  // LOCKOUT | SILENCE
  uint32_t sentMs = 0;
};
static ActiveCommand cmd;

struct CommandResult {
  bool pending = false;
  char id[kCmdIdMax + 1] = "";
  char status[14] = "";  // executed | rejected | failed
  char reason[33] = "";
};
static CommandResult result;
static uint32_t lastPollMs = 0;

// Code change: a delivered or abandoned secret that still has to be deleted.
static bool secretDeletePending = false;
static char secretDeleteId[kCmdIdMax + 1] = "";
static uint8_t secretDeleteAttempts = 0;
static uint8_t resultAttempts = 0;
// A write that keeps failing must not block status, events and commands.
static constexpr uint8_t kMaxWriteAttempts = 3;

static String idToken;
static String refreshToken;
static uint32_t tokenExpiresMs = 0;
static uint32_t lastAuthAttemptMs = 0;
static bool authFailed = false;

static bool wifiWasUp = false;
static uint32_t lastWifiBeginMs = 0;
static bool timeRequested = false;
static bool announcedOnline = false;

// ---------------------------------------------------------------- helpers
static void queueEvent(const char *name) {
  size_t slot;
  if (eventCount == kEventQueueSize) {  // full: drop the oldest
    eventHead = (eventHead + 1) % kEventQueueSize;
    eventCount--;
    Serial.println("[CLOUD] event queue full, oldest event dropped");
  }
  slot = (eventHead + eventCount) % kEventQueueSize;
  snprintf(eventQueue[slot], sizeof(eventQueue[slot]), "%s", name);
  eventCount++;
}

static bool timeValid() { return time(nullptr) > kValidEpochAfter; }

static uint64_t nowEpochMs() { return (uint64_t)time(nullptr) * 1000ULL; }

static bool idValid(const char *id) {
  size_t len = strlen(id);
  if (len == 0 || len > kCmdIdMax) return false;
  for (size_t i = 0; i < len; i++) {
    char c = id[i];
    if (!(isalnum((unsigned char)c) || c == '-' || c == '_')) return false;
  }
  return true;
}

static void setResult(const char *id, const char *status, const char *reason) {
  result.pending = true;
  resultAttempts = 0;
  snprintf(result.id, sizeof(result.id), "%s", id);
  snprintf(result.status, sizeof(result.status), "%s", status);
  snprintf(result.reason, sizeof(result.reason), "%s", reason);
  Serial.printf("[CMD] %s -> %s (%s)\n", id, status, reason);
}

// ---------------------------------------------------------------- UART framing
static uint8_t checksum(const char *s, size_t len) {
  uint8_t cs = 0;
  for (size_t i = 0; i < len; i++) cs ^= (uint8_t)s[i];
  return cs;
}

static void sendPayload(const char *payload) {
  Link.printf("$%s*%02X\n", payload, checksum(payload, strlen(payload)));
}

static char *unframe(char *line) {
  size_t len = strlen(line);
  if (len < 4 || line[0] != '$' || line[len - 3] != '*') return nullptr;
  char hex[3] = {line[len - 2], line[len - 1], '\0'};
  char *end = nullptr;
  long expected = strtol(hex, &end, 16);
  if (end != hex + 2) return nullptr;
  size_t payloadLen = len - 4;
  if (checksum(line + 1, payloadLen) != (uint8_t)expected) return nullptr;
  line[1 + payloadLen] = '\0';
  return line + 1;
}

// ---------------------------------------------------------------- STM32 -> gateway
static void handleStatus(char *payload) {
  // ST,<state>,<failed>,<alarm>,<silenced>,<entry>,<remaining_s>
  char *f[7] = {nullptr};
  int n = 0;
  for (char *p = strtok(payload, ","); p && n < 7; p = strtok(nullptr, ",")) f[n++] = p;
  if (n != 7) return;
  DeviceStatus next;
  next.valid = true;
  snprintf(next.state, sizeof(next.state), "%s", f[1]);
  next.failed = atoi(f[2]);
  next.alarm = atoi(f[3]);
  next.silenced = atoi(f[4]);
  next.entry = atoi(f[5]);
  next.remaining = atol(f[6]);
  // remaining counts down every second during a lockout; push it on each
  // heartbeat only, not as a "change", to keep database writes low.
  bool changed = !dev.valid || strcmp(next.state, dev.state) != 0 || next.failed != dev.failed ||
                 next.alarm != dev.alarm || next.silenced != dev.silenced || next.entry != dev.entry;
  dev = next;
  if (changed) {
    statusDirty = true;
    Serial.printf("[STM32] state=%s failed=%d alarm=%d silenced=%d entry=%d remaining=%ld\n", dev.state,
                  dev.failed, dev.alarm, dev.silenced, dev.entry, dev.remaining);
  }
}

static void handleAck(char *payload) {
  // ACK,<id>,<EXECUTED|REJECTED>,<reason>
  strtok(payload, ",");
  char *id = strtok(nullptr, ",");
  char *res = strtok(nullptr, ",");
  char *reason = strtok(nullptr, ",");
  if (!id || !res || !reason) return;
  if (!cmd.active || strcmp(id, cmd.id) != 0) {
    Serial.printf("[CMD] late/unknown ack %s %s\n", id, res);
    return;
  }
  setResult(cmd.id, strcmp(res, "EXECUTED") == 0 ? "executed" : "rejected", reason);
  cmd.active = false;
}

static void handleLinkLine(char *line) {
  char *payload = unframe(line);
  if (!payload) {
    Serial.println("[LINK] invalid frame dropped");
    return;
  }
  lastRxMs = millis();
  if (!linkUp) {
    linkUp = true;
    statusDirty = true;
    queueEvent("STM32_LINK_UP");
    Serial.println("[LINK] STM32 link UP");
  }
  if (strncmp(payload, "ST,", 3) == 0) {
    handleStatus(payload);
  } else if (strncmp(payload, "EV,", 3) == 0) {
    const char *name = payload + 3;
    bool ok = strlen(name) > 0 && strlen(name) <= 32;
    for (const char *p = name; ok && *p; p++) ok = isupper((unsigned char)*p) || isdigit((unsigned char)*p) || *p == '_';
    if (ok) {
      Serial.printf("[EVENT] %s\n", name);
      queueEvent(name);
    }
  } else if (strncmp(payload, "ACK,", 4) == 0) {
    handleAck(payload);
  } else if (strncmp(payload, "VB,", 3) == 0) {
    // VB,<threshold>,<window_ms>,<period_ms>,<s1>..<sN>
    int values[3 + kVibMaxSamples];
    size_t n = 0;
    for (char *p = strtok(payload + 3, ","); p && n < 3 + kVibMaxSamples; p = strtok(nullptr, ",")) values[n++] = atoi(p);
    if (n >= 4 && values[0] > 0 && values[0] <= 99 && values[1] > 0 && values[1] <= 10000 && values[2] > 0 &&
        values[2] <= 10000) {
      bool any = false;
      vibThreshold = values[0];
      vibWindowMs = values[1];
      vibPeriodMs = values[2];
      vibCount = n - 3;
      for (size_t i = 0; i < vibCount; i++) {
        int s = values[3 + i];
        vibSamples[i] = (uint8_t)(s < 0 ? 0 : s > 99 ? 99 : s);
        any = any || vibSamples[i] > 0;
      }
      if (any) vibDirty = true;  // newest batch replaces an unsent older one
    }
  } else if (strncmp(payload, "DL,", 3) == 0) {
    // DL,<0..99>,<CW|CCW|IDLE>
    char *pos = strtok(payload + 3, ",");
    char *dir = strtok(nullptr, ",");
    if (pos && dir && (strcmp(dir, "CW") == 0 || strcmp(dir, "CCW") == 0 || strcmp(dir, "IDLE") == 0)) {
      int p = atoi(pos);
      if (p >= 0 && p <= 99 && (p != dialPos || strcmp(dir, dialDir) != 0)) {
        dialPos = p;
        snprintf(dialDir, sizeof(dialDir), "%s", dir);
        dialDirty = true;
        lastDialChangeMs = millis();
      }
    }
  }
}

static void pollLink() {
  static char buf[kMaxLine + 1];
  static size_t len = 0;
  static bool overflow = false;
  while (Link.available() > 0) {
    char c = (char)Link.read();
    if (c == '\r') continue;
    if (c == '$') {
      len = 0;  // start of a frame: drop any noise before it (e.g. STM32 reset glitch)
      overflow = false;
    } else if (c != '\n' && ((uint8_t)c < 0x20 || (uint8_t)c > 0x7E)) {
      continue;  // frames are printable ASCII only
    }
    if (c == '\n') {
      buf[len] = '\0';
      if (!overflow && len > 0) handleLinkLine(buf);
      len = 0;
      overflow = false;
    } else if (len < kMaxLine) {
      buf[len++] = c;
    } else {
      overflow = true;
    }
  }
  if (linkUp && millis() - lastRxMs >= kLinkTimeoutMs) {
    linkUp = false;
    statusDirty = true;
    queueEvent("STM32_LINK_LOST");
    Serial.println("[LINK] STM32 link LOST");
  }
}

// ---------------------------------------------------------------- HTTPS
static int httpsRequest(WiFiClientSecure &client, bool reuse, const char *method, const String &url,
                        const String &body, const char *contentType, String *response) {
  HTTPClient http;
  http.setReuse(reuse);
  http.setTimeout(kHttpTimeoutMs);
  http.setConnectTimeout(kHttpTimeoutMs);
  if (!http.begin(client, url)) return -1;
  if (contentType) http.addHeader("Content-Type", contentType);
  int code = http.sendRequest(method, body);
  if (response) *response = code > 0 ? http.getString() : String();
  http.end();
  return code;
}

static String dbUrl(const String &path, const char *query = nullptr) {
  String url = String("https://") + FIREBASE_DB_HOST + "/vaults/" + VAULT_ID + path + ".json?auth=" + idToken;
  if (query) url += query;
  return url;
}

// ---------------------------------------------------------------- Firebase Auth (device user)
static bool storeToken(const String &body, const char *tokenKey, const char *refreshKey, const char *expiresKey) {
  JsonDocument doc;
  if (deserializeJson(doc, body)) return false;
  const char *token = doc[tokenKey];
  const char *refresh = doc[refreshKey];
  const char *expires = doc[expiresKey];
  if (!token || !refresh || !expires) return false;
  idToken = token;
  refreshToken = refresh;
  tokenExpiresMs = millis() + (uint32_t)atol(expires) * 1000UL;
  return true;
}

static bool signIn() {
  JsonDocument req;
  req["email"] = DEVICE_EMAIL;
  req["password"] = DEVICE_PASSWORD;
  req["returnSecureToken"] = true;
  String body;
  serializeJson(req, body);
  String resp;
  int code = httpsRequest(tlsAuth, false, "POST",
                          String("https://identitytoolkit.googleapis.com/v1/accounts:signInWithPassword?key=") + FIREBASE_API_KEY,
                          body, "application/json", &resp);
  if (code == 200 && storeToken(resp, "idToken", "refreshToken", "expiresIn")) {
    Serial.println("[AUTH] device signed in");
    return true;
  }
  Serial.printf("[AUTH] sign-in FAILED (HTTP %d) - check DEVICE_EMAIL / DEVICE_PASSWORD / FIREBASE_API_KEY\n", code);
  if (code > 0) Serial.printf("[AUTH] %s\n", resp.substring(0, 200).c_str());
  return false;
}

static bool refreshIdToken() {
  String body = String("grant_type=refresh_token&refresh_token=") + refreshToken;
  String resp;
  int code = httpsRequest(tlsAuth, false, "POST",
                          String("https://securetoken.googleapis.com/v1/token?key=") + FIREBASE_API_KEY, body,
                          "application/x-www-form-urlencoded", &resp);
  if (code == 200 && storeToken(resp, "id_token", "refresh_token", "expires_in")) {
    Serial.println("[AUTH] token refreshed");
    return true;
  }
  Serial.printf("[AUTH] refresh failed (HTTP %d), signing in again\n", code);
  return false;
}

static bool ensureToken() {
  bool valid = idToken.length() > 0 && (int32_t)(tokenExpiresMs - millis()) > (int32_t)kTokenRefreshMarginMs;
  if (valid) return true;
  if (authFailed && millis() - lastAuthAttemptMs < kAuthRetryMs) return false;
  lastAuthAttemptMs = millis();
  bool ok = (refreshToken.length() > 0 && refreshIdToken()) || signIn();
  authFailed = !ok;
  return ok;
}

static void dropToken() {
  idToken = "";
  tokenExpiresMs = 0;
}

// ---------------------------------------------------------------- database writes
// One database request. Returns true on HTTP 200 (body in *response if given).
// A 401 is either an expired token (get a new one) or a Security Rules denial
// (a new token will not help, so keep it and say what to fix).
static bool dbRequest(const char *method, const String &url, const String &body, const char *what,
                      String *response = nullptr) {
  String resp;
  int code = httpsRequest(tlsDb, true, method, url, body, body.length() > 0 ? "application/json" : nullptr, &resp);
  if (code == 200) {
    if (response) *response = resp;
    return true;
  }
  Serial.printf("[CLOUD] %s failed (HTTP %d)\n", what, code);
  if (code == 401) {
    if (resp.indexOf("Permission denied") >= 0) {
      Serial.printf("[CLOUD] %s: Permission denied by Security Rules. Publish Version_2/firebase/database.rules.json "
                    "and check /devices/<device uid> = \"%s\"\n", what, VAULT_ID);
    } else {
      dropToken();
      Serial.println("[CLOUD] 401: auth token rejected, getting a new one");
    }
  }
  return false;
}

static bool putStatus() {
  JsonDocument doc;
  bool known = linkUp && dev.valid;
  doc["state"] = known ? dev.state : "UNKNOWN";
  doc["failed"] = known ? dev.failed : 0;
  doc["alarm"] = known && dev.alarm != 0;
  doc["silenced"] = known && dev.silenced != 0;
  doc["entry"] = known ? dev.entry : 0;
  doc["remaining"] = known ? dev.remaining : 0;
  doc["stm32"] = linkUp ? "up" : "down";
  doc["rssi"] = WiFi.RSSI();
  doc["updatedAt"][".sv"] = "timestamp";
  String body;
  serializeJson(doc, body);
  return dbRequest("PUT", dbUrl("/status"), body, "status");
}

static bool putDial() {
  JsonDocument doc;
  doc["position"] = dialPos;
  doc["direction"] = dialDir;
  doc["updatedAt"][".sv"] = "timestamp";
  String body;
  serializeJson(doc, body);
  return dbRequest("PUT", dbUrl("/dial"), body, "dial");
}

static bool putVibration() {
  JsonDocument doc;
  doc["threshold"] = vibThreshold;
  doc["windowMs"] = vibWindowMs;
  doc["periodMs"] = vibPeriodMs;
  JsonArray samples = doc["samples"].to<JsonArray>();
  for (size_t i = 0; i < vibCount; i++) samples.add(vibSamples[i]);
  doc["at"][".sv"] = "timestamp";
  String body;
  serializeJson(doc, body);
  return dbRequest("PUT", dbUrl("/vibration"), body, "vibration");
}

static bool postEvent(const char *name) {
  JsonDocument doc;
  doc["name"] = name;
  doc["at"][".sv"] = "timestamp";
  String body;
  serializeJson(doc, body);
  return dbRequest("POST", dbUrl("/events"), body, "event");
}

static bool patchCommand(const char *id, const char *status, const char *reason) {
  JsonDocument doc;
  doc["status"] = status;
  doc["reason"] = reason;
  doc["updatedAt"][".sv"] = "timestamp";
  String body;
  serializeJson(doc, body);
  return dbRequest("PATCH", dbUrl(String("/commands/") + id), body, "command update");
}

static String secretUrl(const char *commandId) {
  return String("https://") + FIREBASE_DB_HOST + "/deviceSecrets/" + VAULT_ID + "/" + commandId + ".json?auth=" + idToken;
}

// "a-b-c", each 0..99.
static bool codeFormatValid(const char *s) {
  if (!s) return false;
  for (int part = 0; part < 3; part++) {
    int digits = 0;
    while (isdigit((unsigned char)*s) && digits < 2) {
      s++;
      digits++;
    }
    if (digits == 0) return false;
    if (part < 2) {
      if (*s != '-') return false;
      s++;
    }
  }
  return *s == '\0';
}

static void scheduleSecretDelete(const char *id) {
  secretDeletePending = true;
  secretDeleteAttempts = 0;
  snprintf(secretDeleteId, sizeof(secretDeleteId), "%s", id);
}

static bool deleteSecret(const char *id) {
  return dbRequest("DELETE", secretUrl(id), String(), "secret delete");
}

// Reads the device-only codes of a code change into current/next. Never printed.
static bool fetchSecret(const char *id, char *current, char *next, size_t size) {
  String resp;
  if (!dbRequest("GET", secretUrl(id), String(), "secret read", &resp) || resp == "null") return false;
  JsonDocument doc;
  bool ok = !deserializeJson(doc, resp);
  const char *c = doc["current"];
  const char *n = doc["next"];
  ok = ok && codeFormatValid(c) && codeFormatValid(n);
  if (ok) {
    snprintf(current, size, "%s", c);
    snprintf(next, size, "%s", n);
  }
  for (size_t i = 0; i < resp.length(); i++) resp[i] = ' ';  // wipe the copy
  return ok;
}

// ---------------------------------------------------------------- commands
static void pollCommands() {
  String resp;
  if (!dbRequest("GET", dbUrl("/commands", "&orderBy=%22status%22&equalTo=%22pending%22&limitToFirst=5"), String(),
                 "command poll", &resp) ||
      resp == "null") {
    return;
  }

  JsonDocument doc;
  if (deserializeJson(doc, resp)) return;
  const char *bestId = nullptr;
  const char *bestKind = nullptr;
  uint64_t bestCreated = UINT64_MAX;
  uint64_t bestExpires = 0;
  for (JsonPair item : doc.as<JsonObject>()) {
    const char *id = item.key().c_str();
    const char *kind = item.value()["kind"];
    uint64_t created = item.value()["createdAt"] | (uint64_t)0;
    uint64_t expires = item.value()["expiresAt"] | (uint64_t)0;
    if (!idValid(id) || !kind || created == 0 || expires == 0) continue;
    if (created < bestCreated) {
      bestId = id;
      bestKind = kind;
      bestCreated = created;
      bestExpires = expires;
    }
  }
  if (!bestId) return;

  char id[kCmdIdMax + 1];
  snprintf(id, sizeof(id), "%s", bestId);
  const char *stmKind = strcmp(bestKind, "lockout") == 0   ? "LOCKOUT"
                        : strcmp(bestKind, "silence") == 0 ? "SILENCE"
                        : strcmp(bestKind, "code") == 0    ? "CODE"
                                                           : nullptr;
  bool isCode = stmKind && strcmp(stmKind, "CODE") == 0;
  Serial.printf("[CMD] picked up %s %s\n", id, bestKind);

  // Fail safe: never execute an unknown, expired or undeliverable command.
  if (!stmKind) {
    setResult(id, "failed", "UNKNOWN_KIND");
    return;
  }
  if (!timeValid()) return;  // cannot check expiry yet: wait for NTP, retry next poll
  if (nowEpochMs() > bestExpires) {
    setResult(id, "failed", "EXPIRED");
    if (isCode) scheduleSecretDelete(id);
    return;
  }
  if (!linkUp) {
    setResult(id, "failed", "DEVICE_OFFLINE");
    if (isCode) scheduleSecretDelete(id);
    return;
  }
  char current[12] = "";
  char next[12] = "";
  if (isCode && !fetchSecret(id, current, next, sizeof(current))) {
    setResult(id, "failed", "NO_PAYLOAD");
    scheduleSecretDelete(id);
    return;
  }
  // Mark it taken BEFORE sending, so it can never be sent twice.
  if (!patchCommand(id, "acknowledged", "SENT_TO_DEVICE")) {
    memset(current, 0, sizeof(current));
    memset(next, 0, sizeof(next));
    return;
  }
  char payload[80];
  if (isCode) {
    snprintf(payload, sizeof(payload), "CMD,%s,CODE,%s,%s", id, current, next);
  } else {
    snprintf(payload, sizeof(payload), "CMD,%s,%s", id, stmKind);
  }
  sendPayload(payload);
  memset(payload, 0, sizeof(payload));  // codes are never kept in RAM
  memset(current, 0, sizeof(current));
  memset(next, 0, sizeof(next));
  if (isCode) scheduleSecretDelete(id);
  cmd.active = true;
  snprintf(cmd.id, sizeof(cmd.id), "%s", id);
  snprintf(cmd.kind, sizeof(cmd.kind), "%s", stmKind);
  cmd.sentMs = millis();
  Serial.printf("[CMD] %s %s sent to STM32\n", stmKind, id);
}

// ---------------------------------------------------------------- Wi-Fi / time
static bool ensureWifi() {
  if (WiFi.status() == WL_CONNECTED) {
    if (!wifiWasUp) {
      wifiWasUp = true;
      Serial.printf("[WIFI] connected, IP %s, RSSI %d dBm\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
      if (!timeRequested) {
        configTime(0, 0, "pool.ntp.org", "time.google.com");
        timeRequested = true;
      }
      statusDirty = true;
    }
    return true;
  }
  if (wifiWasUp) {
    wifiWasUp = false;
    Serial.println("[WIFI] disconnected");
  }
  if (millis() - lastWifiBeginMs >= kWifiRetryMs) {
    lastWifiBeginMs = millis();
    Serial.printf("[WIFI] connecting to \"%s\"...\n", WIFI_SSID);
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }
  return false;
}

// One network action per loop pass, highest priority first, so UART
// reading is never starved for long.
static void cloudStep() {
  uint32_t now = millis();

  if (secretDeletePending) {
    if (deleteSecret(secretDeleteId) || ++secretDeleteAttempts >= kMaxWriteAttempts) {
      if (secretDeleteAttempts >= kMaxWriteAttempts) {
        Serial.println("[CLOUD] giving up on secret delete; the server removes expired secrets on the next request");
      }
      secretDeletePending = false;
    }
    return;
  }
  if (result.pending) {
    if (patchCommand(result.id, result.status, result.reason) || ++resultAttempts >= kMaxWriteAttempts) {
      if (resultAttempts >= kMaxWriteAttempts) {
        Serial.println("[CLOUD] giving up on command update; the web shows it as FAILED / EXPIRED");
      }
      result.pending = false;
    }
    return;
  }
  // Live dial first: it is the only thing that must feel real-time.
  if (dialDirty && now - lastDialPutMs >= kDialMinIntervalMs) {
    lastDialPutMs = now;
    uint32_t t0 = millis();
    if (putDial()) {
      dialDirty = false;  // only the latest value is ever sent
      Serial.printf("[DIAL] %d %s published (%lu ms)\n", dialPos, dialDir, (unsigned long)(millis() - t0));
    }
    return;
  }
  if (vibDirty) {
    vibDirty = false;  // a failed write is simply replaced by the next batch
    putVibration();
    return;
  }
  bool turning = now - lastDialChangeMs < kDialQuietMs;
  if (statusDirty || (!turning && now - lastStatusPutMs >= kStatusHeartbeatMs)) {
    if (putStatus()) {
      statusDirty = false;
      lastStatusPutMs = now;
      if (!announcedOnline) {
        announcedOnline = true;
        queueEvent("GATEWAY_ONLINE");
        Serial.println("[CLOUD] online - status published");
      }
    } else {
      lastStatusPutMs = now;  // back off until the next heartbeat
    }
    return;
  }
  if (eventCount > 0) {
    if (postEvent(eventQueue[eventHead])) {
      eventHead = (eventHead + 1) % kEventQueueSize;
      eventCount--;
    }
    return;
  }
  // Command polling (a ~0.5 s request) pauses while the knob is turning.
  if (!turning && !cmd.active && now - lastPollMs >= kCommandPollMs) {
    lastPollMs = now;
    pollCommands();
  }
}

// ---------------------------------------------------------------- console
static void pollConsole() {
  static char buf[32];
  static size_t len = 0;
  while (Serial.available() > 0) {
    char c = (char)Serial.read();
    if (c == '\r' || c == '\n') {
      if (len == 0) continue;
      buf[len] = '\0';
      len = 0;
      if (strcmp(buf, "status") == 0) {
        Serial.printf("[STATUS] wifi=%s cloud=%s stm32=%s state=%s failed=%d alarm=%d silenced=%d entry=%d events_queued=%u\n",
                      WiFi.status() == WL_CONNECTED ? "UP" : "DOWN", idToken.length() ? "SIGNED_IN" : "NO_TOKEN",
                      linkUp ? "UP" : "DOWN", dev.state, dev.failed, dev.alarm, dev.silenced, dev.entry,
                      (unsigned)eventCount);
      } else {
        Serial.println("Commands: status   (remote commands come from the web dashboard)");
      }
    } else if (len < sizeof(buf) - 1) {
      buf[len++] = (char)tolower((unsigned char)c);
    }
  }
}

// ---------------------------------------------------------------- main
void setup() {
  Serial.begin(115200);
  Link.setRxBufferSize(2048);  // HTTPS calls block; keep STM32 lines meanwhile
  Link.begin(kLinkBaud, SERIAL_8N1, kLinkRxPin, kLinkTxPin);
  delay(200);
  Serial.printf("\n[GATEWAY] Smart Rotary Vault V2 cloud gateway, vault \"%s\", db \"%s\"\n", VAULT_ID, FIREBASE_DB_HOST);

  tlsDb.setCACert(kGoogleRootCAs);
  tlsAuth.setCACert(kGoogleRootCAs);
  tlsDb.setHandshakeTimeout(15);
  tlsAuth.setHandshakeTimeout(15);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  lastWifiBeginMs = millis() - kWifiRetryMs;  // connect immediately
}

void loop() {
  pollLink();
  pollConsole();

  if (cmd.active && millis() - cmd.sentMs >= kAckTimeoutMs) {
    setResult(cmd.id, "failed", "NO_ACK");  // result unknown: never reported as success
    cmd.active = false;
  }

  if (ensureWifi() && timeValid() && ensureToken()) {
    cloudStep();
  }
  delay(5);
}
