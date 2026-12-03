# Smart Rotary Vault — Version 2 (Cloud + Web)

Version 2 connects the vault to the **web dashboard** through **Firebase**.

```text
 STM32 (Version_1 firmware, unchanged)
   │ UART  $ST / $EV / $ACK  ▲ $CMD
   ▼                          │
 ESP32-S3  "vault_cloud"  ── signs in as the DEVICE user ──┐
   │ HTTPS (TLS verified)                                  │
   ▼                                                       │
 Firebase Realtime Database  ◄── Security Rules decide who may read/write
   ▲ live listeners (read-only)        ▲ create commands (Admin SDK)
   │                                   │
 Web dashboard (browser, admin login) ─► Next.js /api/commands (server)
```

| Part | Folder | Change in V2 |
|---|---|---|
| STM32 | `Version_1/STM32/Vault_V1` | **None**. Same firmware, same wiring. |
| ESP32-S3 | `Version_2/ESP32/vault_cloud` | **New**: Wi-Fi + Firebase gateway (replaces `vault_bridge`) |
| Firebase rules | `Version_2/firebase/database.rules.json` | **New** |
| Web | `web/` | Mock data replaced by live Firebase data, real login, real commands |

---

## 1. What You Get

- **Live status** on the dashboard: LOCKED / ENTERING / UNLOCKED / LOCKOUT / ALARM, failed attempts, lockout countdown, Wi-Fi signal.
- **OFFLINE detection**: no gateway update for 30 s → `OFFLINE`; ESP32 up but STM32 silent → `Controller offline`.
- **Live event history** (latest 300), with filters: tamper, wrong codes, unlocks, lockouts, link losses…
- **Remote commands** from the web: **Request lockout** and **Change code**. There is no remote silence: an alarm is cleared only at the vault (code, or its RESET button). Each command:
  - needs a confirmation click and an **administrator** account,
  - is created **only by the server** (`/api/commands`), never by the browser,
  - has a unique ID, expires after 30 s, and is stored with who requested it (audit trail),
  - shows `COMMAND PENDING → SENT TO DEVICE → EXECUTED / REJECTED / FAILED`, and shows success **only after the STM32 confirms**.
- **Change the vault code** from **Device info → Vault code**:
  - you must type the **current** code; the STM32 checks it (wrong = failed attempt, 3 → lockout),
  - only while the vault is **LOCKED** and online,
  - the codes go only to `deviceSecrets` (no browser can read it), the ESP32 deletes them right after delivery, and they are never logged,
  - the STM32 saves the new code in flash: it survives resets and power loss.
- **Tamper graph**: live chart of KY-002 vibration pulses per 0.5 s over the last 60 s, with the trigger line (≥ 3) and TAMPER markers, so you can see what level sets off the alarm. Only seconds with vibration are sent; quiet time shows as 0. The graph starts empty when the page opens (no history is stored).
- **Live dial**: the dial number (0–99), rotation direction and an animation follow the knob in near real time (about 0.3–1 s delay). ⚠️ Project owner decision (2026-12-01): anyone who can see the dashboard or read the database can follow a code while it is entered.
- **No remote unlock** exists anywhere.

---

## 2. One-Time Firebase Setup (Firebase console)

Open <https://console.firebase.google.com> and sign in with a Google account.

### 2.1 Create the project
1. **Add project** (or **Create a project**) → name it, e.g. `smart-rotary-vault` → Continue.
2. Google Analytics: **off** (not needed) → **Create project** → **Continue**.

### 2.2 Create the Realtime Database
1. Left menu **Build → Realtime Database → Create Database**.
2. Location: **Singapore (asia-southeast1)** → Next.
3. Choose **Start in locked mode** → **Enable**.
4. Copy the database URL shown at the top, e.g. `https://smart-rotary-vault-default-rtdb.asia-southeast1.firebasedatabase.app`.

### 2.3 Turn on email/password login
1. **Build → Authentication → Get started**.
2. **Sign-in method** tab → **Email/Password** → enable the first switch → **Save**.

### 2.4 Create two users
**Authentication → Users → Add user**, twice:

| User | Email (example) | Password | Used by |
|---|---|---|---|
| Administrator | your own email | your choice | You, in the web dashboard |
| Device | `vault-01-device@srv.local` (any made-up address) | **long random** (20+ chars) | The ESP32 |

Copy the **User UID** of each one from the Users table.

### 2.5 Give the users their roles
**Realtime Database → Data** tab. Hover the root line → click **+**:

1. Name `admins`, then click **+** on it → Name = *administrator UID*, Value = `true` → **Add**.
2. Root **+** → Name `devices` → **+** → Name = *device UID*, Value = `vault-01` → **Add**.

The result must look like:
```text
<root>
├── admins
│   └── Xy12...AdminUid: true
└── devices
    └── Ab34...DeviceUid: "vault-01"
```
Type `true` as a boolean (no quotes). Add more administrators the same way under `admins`.

### 2.6 Publish the Security Rules
1. **Realtime Database → Rules** tab.
2. Delete everything, paste the whole content of [`firebase/database.rules.json`](firebase/database.rules.json).
3. **Publish**.

### 2.7 Get the web app config
1. Gear icon → **Project settings** → **General** → *Your apps* → click the **`</>`** (Web) icon.
2. Nickname `srv-web` → **Register app** (no hosting needed).
3. Copy the values of `apiKey`, `authDomain`, `databaseURL`, `projectId`, `appId`.

The **Web API Key** (same `apiKey`) is also needed by the ESP32.

### 2.8 Get the server credential (secret)
1. **Project settings → Service accounts → Generate new private key → Generate key**.
2. A JSON file downloads. **Keep it secret. Never put it in the repository.**
3. You need three values from it: `project_id`, `client_email`, `private_key`.

---

## 3. Web App — Set Up and Run

```bat
cd C:\Year3-1\Embedded\Project\smart-rotary-vault\web
copy .env.example .env.local
notepad .env.local
```

Fill in `.env.local`:

| Variable | Value from |
|---|---|
| `NEXT_PUBLIC_FIREBASE_API_KEY` | §2.7 `apiKey` |
| `NEXT_PUBLIC_FIREBASE_AUTH_DOMAIN` | §2.7 `authDomain` |
| `NEXT_PUBLIC_FIREBASE_DATABASE_URL` | §2.7 `databaseURL` |
| `NEXT_PUBLIC_FIREBASE_PROJECT_ID` | §2.7 `projectId` |
| `NEXT_PUBLIC_FIREBASE_APP_ID` | §2.7 `appId` |
| `FIREBASE_PROJECT_ID` | §2.8 JSON `project_id` |
| `FIREBASE_CLIENT_EMAIL` | §2.8 JSON `client_email` |
| `FIREBASE_PRIVATE_KEY` | §2.8 JSON `private_key`: copy it **exactly** as it appears in the JSON (one line with `\n` inside), wrapped in double quotes |
| `FIREBASE_DATABASE_URL` | same as `NEXT_PUBLIC_FIREBASE_DATABASE_URL` |

Then:

```bat
pnpm install
pnpm dev
```

Open <http://localhost:3000> → log in with the **administrator** account.

| You see | Meaning |
|---|---|
| Login page, then the dashboard | Working |
| "Firebase not configured" | `.env.local` missing or not filled → fix, then stop and restart `pnpm dev` |
| "Access denied … not listed as a vault administrator" | UID not under `/admins`, or value is the text `"true"` instead of `true` (§2.5) |
| Dashboard shows **OFFLINE** / "No status received yet" | Normal until the ESP32 is running (§4) |

Other commands (run in `web/`): `pnpm lint`, `pnpm exec tsc --noEmit`, `pnpm test`, `pnpm build`.

---

## 4. ESP32 Gateway — Set Up and Upload

1. Copy `Version_2\ESP32\vault_cloud\include\secrets.example.h` → `secrets.h` (same folder) and fill in:

   | Define | Value |
   |---|---|
   | `WIFI_SSID` / `WIFI_PASSWORD` | 2.4 GHz Wi-Fi (phone hotspot recommended) |
   | `FIREBASE_API_KEY` | §2.7 `apiKey` |
   | `FIREBASE_DB_HOST` | database URL **without** `https://` and without `/` |
   | `DEVICE_EMAIL` / `DEVICE_PASSWORD` | the **device** user from §2.4 |
   | `VAULT_ID` | `vault-01` |

2. Upload and watch:

   ```bat
   cd C:\Year3-1\Embedded\Project\smart-rotary-vault\Version_2\ESP32\vault_cloud
   C:\Users\NIHKOOL\.platformio\penv\Scripts\pio.exe run -t upload
   C:\Users\NIHKOOL\.platformio\penv\Scripts\pio.exe device monitor
   ```

3. Expected monitor output:

   ```text
   [GATEWAY] Smart Rotary Vault V2 cloud gateway, vault "vault-01", db "...firebasedatabase.app"
   [WIFI] connecting to "MyHotspot"...
   [WIFI] connected, IP 192.168.x.x, RSSI -48 dBm
   [AUTH] device signed in
   [LINK] STM32 link UP
   [STM32] state=LOCKED failed=0 alarm=0 entry=0 remaining=0
   [CLOUD] online - status published
   ```
   Type `status` + Enter in the monitor at any time.

---

## 5. Start the Whole System (every time)

1. **Wiring** as in [Version_1/WIRING.md](../Version_1/WIRING.md) (unchanged). ESP32 GPIO17/18 ↔ Nucleo PA10/PA9, common GND.
2. **STM32**: power the Nucleo (it keeps the Version_1 firmware). Open COM3 if you want its log.
3. **ESP32**: power it (USB on the `COM` port). It joins Wi-Fi and signs in by itself.
4. **Web**: `cd web` → `pnpm dev` → <http://localhost:3000> → log in.
5. Within ~10 s the header shows **LIVE / DEVICE ONLINE** and the status shows **LOCKED**.

---

## 6. Test Checklist (Cloud)

| # | Do | Expected on the web | Pass |
|---|---|---|---|
| C1 | Start everything | Header `LIVE / DEVICE ONLINE`, status `LOCKED`, event `Gateway online` | ☐ |
| C2 | Turn the knob a few clicks | Status `ENTERING`; dial number and 3D dial follow the knob within ~1 s; direction CW/CCW, then `Stationary` | ☐ |
| C3 | Enter the correct code | `UNLOCKED`, door opens in 3D view, event `Vault unlocked` | ☐ |
| C4 | Press the knob | `LOCKED`, event `Vault secured` | ☐ |
| C5 | 3 wrong codes | `LOCKOUT`, countdown, events `Access denied` ×3 + `Access lockout` | ☐ |
| C6 | Shake the KY-002 | Red **TAMPER DETECTED** banner, `ALARM`, event `Tamper detected` | ☐ |
| C7 | During the alarm, press the Nucleo's RESET button | Siren stops, `LOCKED`, event *Alarm cleared by reset* | ☐ |
| C8 | Clear the alarm with the code at the vault | `LOCKED`, event `Alarm cleared` | ☐ |
| C9 | **Request lockout** → confirm | `EXECUTED`, status `LOCKOUT`, 300 s countdown, servo locked | ☐ |
| C10 | Unplug the ESP32 | After ≤ 30 s: `OFFLINE`, buttons disabled | ☐ |
| C11 | ESP32 on, unplug the UART wires | After ~12–30 s: `Controller offline`, event `Controller link lost` | ☐ |
| C12 | Log in with an account not in `/admins` | "Access denied" screen; no data visible | ☐ |
| C14 | Device info → Vault code: current `12 5 30`, new `1 2 3` twice → confirm | `CODE CHANGED`, event `Vault code changed`; then `1-2-3` opens the vault and `12-5-30` does not | ☐ |
| C15 | Change code with a **wrong** current code | `REJECTED / WRONG_CODE`, failed attempts +1 | ☐ |
| C16 | Firebase console → Data → `deviceSecrets` after C14 | Empty (secret deleted by the gateway) | ☐ |
| C17 | Tap the KY-002 lightly, then shake it | Tamper graph shows small steps below the dashed TRIGGER line, then a step to ≥ 3 with a red TAMPER marker (~1–2 s delay) | ☐ |
| C13 | Firebase console → Data: try to view as another user / Rules playground: unauthenticated read of `/vaults` | Denied | ☐ |

---

## 7. Data Contract (Firebase)

```text
admins/{uid}: true                         ← set by hand in the console
devices/{uid}: "vault-01"                  ← set by hand in the console
deviceSecrets/vault-01/{commandId}: { current, next, expiresAt }   ← code change only, device-only, deleted after use
vaults/vault-01/
  status:   { state, failed, alarm, entry, remaining, stm32, rssi, updatedAt }
  dial:     { position, direction, updatedAt }   ← live dial (CW | CCW | IDLE)
  vibration: { threshold, windowMs, periodMs, samples[1-8], at }   ← latest non-zero 1 s batch for the tamper graph
  events/{pushId}:   { name, at }
  commands/{pushId}: { kind, status, reason, createdAt, expiresAt, requestedBy, requestedByEmail, updatedAt }
```

| Field | Values |
|---|---|
| `status.state` | `UNKNOWN`, `LOCKED`, `ENTERING`, `UNLOCKED`, `LOCKOUT`, `ALARM` |
| `status.entry` | numbers entered so far (0–3) — never the numbers |
| `status.stm32` | `up` / `down` (UART link as seen by the ESP32) |
| `status.updatedAt`, `events.at`, `commands.createdAt` | server timestamps (ms) |
| `events.name` | the STM32 event names from [UART_PROTOCOL.md](../Version_1/UART_PROTOCOL.md) plus `GATEWAY_ONLINE`, `STM32_LINK_LOST`, `STM32_LINK_UP` |
| `commands.kind` | `lockout`, `code` (the record never contains codes) |
| `commands.status` | `pending` → `acknowledged` → `executed` / `rejected` / `failed` |
| `commands.reason` | STM32 reason (`OK`, `NOT_IN_ALARM`, `IN_ALARM`, `ALREADY_LOCKOUT`, `NOT_LOCKED`, `WRONG_CODE`, `STORE_FAILED`) or gateway reason (`EXPIRED`, `DEVICE_OFFLINE`, `NO_ACK`, `NO_PAYLOAD`) |

### Who may do what (enforced by the Security Rules)

| Data | Read | Write |
|---|---|---|
| `admins`, `devices` | only your own entry | nobody (console only) |
| `vaults/*/status`, `dial`, `vibration`, `events` | administrators | the device user only; events append-only |
| `deviceSecrets/*` | device only | server creates; device may only **delete** |
| `vaults/*/commands` | administrators + device | **create**: server only (Admin SDK). **update**: device only, only while `pending`/`acknowledged`, cannot change kind/time/requester |

---

## 8. Troubleshooting

| Problem | Check |
|---|---|
| `[AUTH] sign-in FAILED (HTTP 400)` | Device email/password wrong, or Email/Password sign-in not enabled (§2.3) |
| `[CLOUD] status failed (HTTP 401)` | Device UID missing under `/devices`, or value is not exactly `vault-01`, or rules not published |
| `[CLOUD] ... (HTTP 404)` | `FIREBASE_DB_HOST` wrong |
| `[CLOUD] ... (HTTP -1)` | No internet / TLS blocked (university Wi-Fi with login pages does not work) |
| Web: command returns "Server Firebase credentials are not configured" | `FIREBASE_*` server variables missing in `.env.local`; restart `pnpm dev` |
| Web: command returns "Vault is offline" | ESP32 not publishing, or STM32 link down |
| Command ends `FAILED / NO_ACK` | STM32 did not answer within 5 s: check the UART wires (PA9/PA10) |
| Command ends `FAILED / EXPIRED` | ESP32 picked it up more than 30 s late (Wi-Fi slow / gateway restarted) |
| Web shows OFFLINE although the ESP32 log looks fine | PC clock very wrong (staleness uses your PC time vs. server time) |

---

## 9. Verification Status (2026-12-01)

- Web: `tsc --noEmit` ✅, `eslint` ✅, unit tests ✅ (7/7, `pnpm test`), `next build` compiled all routes ✅. The build then stopped on a Next.js security advisory for the installed `next@16.4.3` (see the note in the session); upgrading Next.js is recommended.
- ESP32 `vault_cloud`: compiles ✅ (`pio run`). **Not yet run on hardware.**
- Firebase rules: written against the contract above. **Not yet published / tested** against a real project.
- **End-to-end (STM32 → ESP32 → Firebase → web) has not been tested yet.** Use §6.

## 10. Not Included

- Hosting the web app on the internet (it runs locally with `pnpm dev`). Deploying (e.g. Vercel) needs the same environment variables set on the host.
- Admin management from the web (admins are added in the Firebase console).
- Push notifications / email alerts.
