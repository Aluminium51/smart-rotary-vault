// Smart Rotary Vault V1 - ESP32-S3 UART bridge.
//
// - Receives status ($ST), events ($EV) and command answers ($ACK) from the
//   STM32 over UART1 and prints them on the USB serial monitor.
// - Lets you type "lockout" or "silence" in the serial monitor. Each command
//   gets a unique ID and is shown as done ONLY after the STM32 answers.
// - Detects a lost STM32 link (no status for 12 s) and refuses to send
//   commands while the link is down.
//
// The ESP32 never decides anything about the vault. Protocol:
// Version_1/UART_PROTOCOL.md

#include <Arduino.h>
#include <esp_system.h>

// UART1 wired to the Nucleo: GPIO17 (TX) -> PA10, GPIO18 (RX) <- PA9.
static constexpr int kLinkTxPin = 17;
static constexpr int kLinkRxPin = 18;
static constexpr uint32_t kLinkBaud = 115200;
static constexpr size_t kMaxLine = 96;
static constexpr uint32_t kLinkTimeoutMs = 12000;  // heartbeat is every 5 s
static constexpr uint32_t kAckTimeoutMs = 5000;

static HardwareSerial Link(1);

struct LineReader {
  char buf[kMaxLine + 1];
  size_t len = 0;
  bool overflow = false;

  // Returns true when a complete line is ready in buf.
  bool feed(char c) {
    if (c == '\r' || c == '\n') {
      if (len == 0 && !overflow) return false;  // ignore empty lines
      bool ok = !overflow;
      buf[len] = '\0';
      len = 0;
      overflow = false;
      if (!ok) Serial.println("[BRIDGE] line too long, dropped");
      return ok;
    }
    if (len < kMaxLine) {
      buf[len++] = c;
    } else {
      overflow = true;
    }
    return false;
  }
};

static LineReader linkReader;
static LineReader consoleReader;

static bool linkUp = false;
static uint32_t lastRxMs = 0;
static String lastStatus;

static bool cmdPending = false;
static char pendingId[25];
static char pendingKind[10];
static uint32_t pendingSentMs = 0;

// ---------------------------------------------------------------- framing
static uint8_t checksum(const char *s, size_t len) {
  uint8_t cs = 0;
  for (size_t i = 0; i < len; i++) cs ^= (uint8_t)s[i];
  return cs;
}

static void sendPayload(const char *payload) {
  Link.printf("$%s*%02X\n", payload, checksum(payload, strlen(payload)));
}

// Checks "$payload*CS" and returns the payload (in place), or nullptr.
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

// ---------------------------------------------------------------- STM32 -> ESP32
static void printStatus(char *fields) {
  // ST,<state>,<failed>,<alarm>,<silenced>,<entry>,<remaining_s>
  char *f[7] = {nullptr};
  int n = 0;
  for (char *p = strtok(fields, ","); p && n < 7; p = strtok(nullptr, ",")) f[n++] = p;
  if (n != 7) {
    Serial.println("[BRIDGE] bad status line");
    return;
  }
  String text = String("state=") + f[1] + " failed=" + f[2] + " alarm=" + f[3] +
                " silenced=" + f[4] + " entry=" + f[5] + "/3 remaining=" + f[6] + "s";
  // Print only when something changed. The heartbeat repeats the same status
  // every 5 s; during a lockout the countdown changes, so it prints each time.
  if (text != lastStatus) {
    Serial.printf("[STATUS] %s\n", text.c_str());
    lastStatus = text;
  }
}

static void handleAck(char *fields) {
  // ACK,<id>,<EXECUTED|REJECTED>,<reason>
  char *type = strtok(fields, ",");
  char *id = strtok(nullptr, ",");
  char *result = strtok(nullptr, ",");
  char *reason = strtok(nullptr, ",");
  (void)type;
  if (!id || !result || !reason) {
    Serial.println("[BRIDGE] bad ack line");
    return;
  }
  if (cmdPending && strcmp(id, pendingId) == 0) {
    Serial.printf("[CMD] %s %s -> %s (%s)\n", pendingKind, id, result, reason);
    cmdPending = false;
  } else {
    Serial.printf("[CMD] late/unknown ack %s %s (%s)\n", id, result, reason);
  }
}

static void handleLinkLine(char *line) {
  char *payload = unframe(line);
  if (!payload) {
    Serial.printf("[BRIDGE] invalid frame dropped: \"%s\"\n", line);
    return;
  }
  lastRxMs = millis();
  if (!linkUp) {
    linkUp = true;
    Serial.println("[BRIDGE] STM32 link UP");
  }

  if (strncmp(payload, "ST,", 3) == 0) {
    printStatus(payload);
  } else if (strncmp(payload, "EV,", 3) == 0) {
    Serial.printf("[EVENT] %s\n", payload + 3);
  } else if (strncmp(payload, "ACK,", 4) == 0) {
    handleAck(payload);
  } else {
    Serial.printf("[BRIDGE] unknown message: %s\n", payload);
  }
}

// ---------------------------------------------------------------- console -> STM32
static void sendCommand(const char *kind) {
  if (!linkUp) {
    Serial.println("[CMD] STM32 offline - command NOT sent");
    return;
  }
  if (cmdPending) {
    Serial.printf("[CMD] wait: %s %s is still waiting for an answer\n", pendingKind, pendingId);
    return;
  }
  snprintf(pendingId, sizeof(pendingId), "C-%08lX", (unsigned long)esp_random());
  snprintf(pendingKind, sizeof(pendingKind), "%s", kind);
  char payload[48];
  snprintf(payload, sizeof(payload), "CMD,%s,%s", pendingId, kind);
  sendPayload(payload);
  cmdPending = true;
  pendingSentMs = millis();
  Serial.printf("[CMD] %s %s sent - waiting for STM32...\n", kind, pendingId);
}

static void printHelp() {
  Serial.println("Commands (type + Enter):");
  Serial.println("  lockout  - ask the vault to lock out for 5 min");
  Serial.println("  silence  - ask the vault to stop the alarm sound");
  Serial.println("  status   - show the last status");
  Serial.println("  help     - this list");
}

static void handleConsoleLine(char *line) {
  for (char *p = line; *p; p++) *p = (char)tolower((unsigned char)*p);
  if (strcmp(line, "lockout") == 0) {
    sendCommand("LOCKOUT");
  } else if (strcmp(line, "silence") == 0) {
    sendCommand("SILENCE");
  } else if (strcmp(line, "status") == 0) {
    Serial.printf("[STATUS] link=%s %s\n", linkUp ? "UP" : "DOWN",
                  lastStatus.length() ? lastStatus.c_str() : "(none yet)");
  } else {
    printHelp();
  }
}

// ---------------------------------------------------------------- main
void setup() {
  Serial.begin(115200);
  Link.begin(kLinkBaud, SERIAL_8N1, kLinkRxPin, kLinkTxPin);
  delay(200);
  Serial.printf("\n[BRIDGE] Smart Rotary Vault V1 bridge, UART1 TX=GPIO%d RX=GPIO%d @%lu\n",
                kLinkTxPin, kLinkRxPin, (unsigned long)kLinkBaud);
  printHelp();
}

void loop() {
  while (Link.available() > 0) {
    if (linkReader.feed((char)Link.read())) handleLinkLine(linkReader.buf);
  }
  while (Serial.available() > 0) {
    if (consoleReader.feed((char)Serial.read())) handleConsoleLine(consoleReader.buf);
  }

  uint32_t now = millis();
  if (linkUp && (now - lastRxMs) >= kLinkTimeoutMs) {
    linkUp = false;
    Serial.println("[BRIDGE] STM32 link LOST (no status for 12 s)");
  }
  if (cmdPending && (now - pendingSentMs) >= kAckTimeoutMs) {
    cmdPending = false;
    Serial.printf("[CMD] %s %s -> TIMEOUT: no answer. Result UNKNOWN - check status.\n",
                  pendingKind, pendingId);
  }
}
