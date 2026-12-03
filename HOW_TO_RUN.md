# How to Run — Smart Rotary & Tamper Vault

A step-by-step guide for anyone who has just cloned this repository and wants to run the whole system: the **vault hardware** (STM32 + sensors + servo), the **ESP32-S3 cloud gateway**, **Firebase**, and the **web dashboard**.

Plan for about **1–2 hours** the first time. Most of it is installing tools and the one-time Firebase setup.

```text
 KY-040 knob ┐
 KY-002 tamper├─ STM32 Nucleo-F411RE ──UART── ESP32-S3 ──Wi-Fi/HTTPS── Firebase ── Web dashboard
 KY-006 buzzer│   (decides everything)         (gateway)                (database)   (Next.js)
 SG90 servo  ─┘
```

> The STM32 works fully on its own. You can stop after **Part 4** and have a working offline vault, then add the cloud parts later.

---

## Contents

1. [What you need](#1-what-you-need)
2. [Clone and look around](#2-clone-and-look-around)
3. [Wire the hardware](#3-wire-the-hardware)
4. [STM32 — build and flash the vault firmware](#4-stm32--build-and-flash-the-vault-firmware)
5. [Firebase — one-time cloud setup](#5-firebase--one-time-cloud-setup)
6. [Web dashboard — configure and run](#6-web-dashboard--configure-and-run)
7. [ESP32-S3 — configure and upload the gateway](#7-esp32-s3--configure-and-upload-the-gateway)
8. [Start the whole system (every time)](#8-start-the-whole-system-every-time)
9. [Using the vault](#9-using-the-vault)
10. [Quick test](#10-quick-test)
11. [Troubleshooting](#11-troubleshooting)
12. [Secrets — what never goes into git](#12-secrets--what-never-goes-into-git)
13. [Where to read more](#13-where-to-read-more)

---

## 1. What you need

### Hardware

| Part | Notes |
|---|---|
| STM32 **Nucleo-F411RE** | Main controller |
| **ESP32-S3** dev board (N16R8) | Cloud gateway. Use its `COM`/`UART` USB port |
| **KY-040** rotary encoder | Code entry knob |
| **KY-002** vibration sensor | Tamper detection |
| **KY-006** passive buzzer | Sounds and alarm |
| **SG90** micro servo | Lock latch |
| 5V supply for the servo (recommended) | USB power bank / 5V adapter / 4×AA. Its GND must join the Nucleo GND |
| 2 USB cables, Dupont wires, breadboard | One cable per board |
| 2.4 GHz Wi-Fi | A phone hotspot works best. 5 GHz and Wi-Fi with a login web page do **not** work |

### Software

| Tool | Version | Used for |
|---|---|---|
| **Git** | any | Clone the repo |
| **STM32CubeIDE** | 2.x (tested 2.2.0) | Build and flash the STM32 |
| STM32CubeMX | 6.x (tested 6.18) | **Only** if you change pins/peripherals (`.ioc`) |
| STM32CubeProgrammer | any | Optional: "Full chip erase" to reset saved state |
| **VS Code + PlatformIO IDE** extension | latest | Build and upload the ESP32 |
| **Node.js** | 22.x (tested 22.14) | Web app |
| **pnpm** | 11.x — run `corepack enable` once | Web package manager (do **not** use npm/yarn) |
| A serial terminal | Tera Term, or the CubeIDE / PlatformIO monitor | Read the boards' logs |
| A Google account | | Firebase |

---

## 2. Clone and look around

```bash
git clone <repository-url>
cd smart-rotary-vault
```

| Folder | What it is |
|---|---|
| `Version_1/` | **STM32 vault firmware** (`STM32/Vault_V1`), offline ESP32 bridge, wiring, UART protocol, tests |
| `Version_2/` | **ESP32 cloud gateway** (`ESP32/vault_cloud`), **Firebase rules**, cloud setup guide |
| `web/` | **Next.js web dashboard** |
| `Plan/` | State machine design and decisions |
| `docs/ARCHITECTURE.md` | System architecture and data contract |
| `DeviceTesting/` | Single-device hardware tests (used during bring-up; not needed to run the system) |
| `firmware/` | Placeholder (unused) |

---

## 3. Wire the hardware

**Unplug every USB cable before wiring.** Full table, diagram and safety notes: [Version_1/WIRING.md](Version_1/WIRING.md).

| Device pin | Nucleo pin (MCU) |
|---|---|
| KY-040 `CLK` / `DT` / `SW` | A0 (PA0) / A1 (PA1) / D4 (PB5) |
| KY-040 `+` / `GND` | **3V3** / GND |
| KY-002 `S` / middle `+` / `-` | D7 (PA8) / **3V3** / GND |
| KY-006 `S` / `-` | D5 (PB4) / GND (middle pin unused) |
| SG90 orange / red / brown | D10 (PB6) / **5V supply** / GND |
| ESP32 GPIO18 / GPIO17 / GND | D8 (PA9) / D2 (PA10) / GND |

Must-know rules:
- KY-040 and KY-002 on **3V3 only**.
- **Common ground**: Nucleo GND, servo supply GND and ESP32 GND all connected.
- **Never** connect 3V3/5V between the Nucleo and the ESP32. Each board is powered by its own USB.
- ESP32 TX→Nucleo RX and RX→TX (crossed), as in the table.
- If the Nucleo resets when the servo moves, the servo needs its own 5V supply.

---

## 4. STM32 — build and flash the vault firmware

The CubeIDE project is in the repo, ready to build: `Version_1/STM32/Vault_V1`.

1. Open **STM32CubeIDE** (pick any workspace folder **outside** the repo).
2. `File → Import… → General → Existing Projects into Workspace → Next`.
3. **Select root directory** → browse to `<repo>/Version_1/STM32/Vault_V1` → make sure `Vault_V1` is ticked → **Finish**.
4. Right-click **Vault_V1** → **Build Project** → the Console must end with `0 errors`.
5. Plug in the Nucleo (USB) → `Run → Run As → STM32 C/C++ Application` → OK.
6. Open a serial terminal on the **ST-LINK Virtual COM port** (Device Manager → *STMicroelectronics STLink Virtual COM Port*, e.g. `COM3`), **115200** baud → press the black **RESET** button.

Expected:
```text
[VAULT] Smart Rotary Vault V1 boot, SYSCLK=84000000 Hz
[SERVO] LOCK (500 us)
[VAULT] code: default from vault_config.h
[VAULT] restored failed=0 kind=0
[VAULT] event BOOT
[VAULT] BOOT -> LOCKED
```

Notes:
- All settings (default code, timings, servo angles, tone pitches) are in `Version_1/STM32/Vault_V1/Core/Inc/vault_config.h`.
- Only edit generated files (`main.c`, …) inside `/* USER CODE BEGIN … END */` blocks. The vault code lives in `Core/Src/vault_*.c`.
- To change pins or peripherals, follow [Version_1/STM32/CUBEMX_SETUP.md](Version_1/STM32/CUBEMX_SETUP.md) in STM32CubeMX (CubeIDE 2.x cannot edit `.ioc` files).

**Offline check:** you can already use the vault now — see [§9](#9-using-the-vault).

---

## 5. Firebase — one-time cloud setup

Each team/person needs their **own** Firebase project. Detailed clicks: [Version_2/README.md §2](Version_2/README.md#2-one-time-firebase-setup-firebase-console).

1. <https://console.firebase.google.com> → **Create a project** (Analytics off).
2. **Build → Realtime Database → Create Database** → location **Singapore (asia-southeast1)** → **locked mode**. Copy the database URL.
3. **Build → Authentication → Get started → Sign-in method → Email/Password → Enable**.
4. **Authentication → Users → Add user** twice:
   - an **administrator** (your email) — for the web,
   - a **device** user, e.g. `vault-01-device@srv.local` with a long random password — for the ESP32.
   Copy both **User UIDs**.
5. **Realtime Database → Data**, add:
   ```text
   admins/<administrator UID> = true          (boolean, no quotes)
   devices/<device UID>       = "vault-01"
   ```
6. **Realtime Database → Rules** → paste the whole of [`Version_2/firebase/database.rules.json`](Version_2/firebase/database.rules.json) → **Publish**.
   *Publish again every time this file changes in the repo.*
7. **Project settings → General → Your apps → `</>` (Web)** → register → copy `apiKey`, `authDomain`, `databaseURL`, `projectId`, `appId`.
8. **Project settings → Service accounts → Generate new private key** → save the JSON **outside the repository**. It is secret.

---

## 6. Web dashboard — configure and run

```bash
cd web
corepack enable          # once per machine, provides pnpm
pnpm install
cp .env.example .env.local      # Windows cmd: copy .env.example .env.local
```

Fill in `web/.env.local` (no quotes, except the private key):

| Variable | From |
|---|---|
| `NEXT_PUBLIC_FIREBASE_API_KEY` | step 5.7 `apiKey` |
| `NEXT_PUBLIC_FIREBASE_AUTH_DOMAIN` | step 5.7 `authDomain` |
| `NEXT_PUBLIC_FIREBASE_DATABASE_URL` | step 5.7 `databaseURL` |
| `NEXT_PUBLIC_FIREBASE_PROJECT_ID` | step 5.7 `projectId` |
| `NEXT_PUBLIC_FIREBASE_APP_ID` | step 5.7 `appId` |
| `FIREBASE_PROJECT_ID` | service-account JSON `project_id` |
| `FIREBASE_CLIENT_EMAIL` | service-account JSON `client_email` |
| `FIREBASE_PRIVATE_KEY` | service-account JSON `private_key` — the **whole** value incl. `-----BEGIN PRIVATE KEY-----` … `-----END PRIVATE KEY-----\n`, on **one line**, keeping the `\n`, inside **double quotes** |
| `FIREBASE_DATABASE_URL` | same as `NEXT_PUBLIC_FIREBASE_DATABASE_URL` |

Run it:
```bash
pnpm dev
```
Open <http://localhost:3000> → log in with the **administrator** account. The dashboard shows **OFFLINE** until the ESP32 runs (next part) — that is expected.

> After editing `.env.local`, always **stop (Ctrl+C) and restart** `pnpm dev`.

Other commands (in `web/`): `pnpm lint`, `pnpm exec tsc --noEmit`, `pnpm test`, `pnpm build`.

---

## 7. ESP32-S3 — configure and upload the gateway

Project: `Version_2/ESP32/vault_cloud` (PlatformIO).

1. **Credentials:** copy `include/secrets.example.h` → `include/secrets.h` (same folder) and fill in. **Every value in double quotes**:

   | Define | Value |
   |---|---|
   | `WIFI_SSID`, `WIFI_PASSWORD` | 2.4 GHz Wi-Fi |
   | `FIREBASE_API_KEY` | step 5.7 `apiKey` |
   | `FIREBASE_DB_HOST` | database URL **without** `https://` and without trailing `/` |
   | `DEVICE_EMAIL`, `DEVICE_PASSWORD` | the **device** user from step 5.4 |
   | `VAULT_ID` | `vault-01` |

2. **COM port:** `platformio.ini` has `upload_port = COM4` / `monitor_port = COM4` for the original developer's PC. Plug in the ESP32 (`COM`/`UART` USB port), check its port in Device Manager (*USB-Enhanced-SERIAL CH343*), and change both lines — or delete them to let PlatformIO auto-detect.
3. **Upload** — in VS Code open the folder `Version_2/ESP32/vault_cloud`, then use the PlatformIO toolbar (**→ Upload**, then **🔌 Serial Monitor**), or in a PlatformIO terminal:
   ```bash
   pio run -t upload
   pio device monitor
   ```
   - First build downloads the toolchain and ArduinoJson (a few minutes).
   - `platform = espressif32@6.9.0` is **pinned on purpose** — do not remove the version.
   - Stuck at `Connecting...`: hold **BOOT**, press **RST**, release **BOOT**.
   - Close the monitor (Ctrl+C) before uploading again.
   - `pio` not found in a normal terminal? Use the PlatformIO terminal in VS Code (PlatformIO icon → *New Terminal*).

Expected monitor output:
```text
[WIFI] connected, IP 192.168.x.x, RSSI -50 dBm
[AUTH] device signed in
[LINK] STM32 link UP
[CLOUD] online - status published
```

---

## 8. Start the whole system (every time)

1. Hardware wired (Part 3).
2. **Nucleo** plugged in (it keeps its firmware; no re-flash needed).
3. **ESP32** plugged in (joins Wi-Fi and signs in by itself).
4. `cd web` → `pnpm dev` → <http://localhost:3000> → log in.
5. Within ~10 s the header shows **LIVE / DEVICE ONLINE** and the status **LOCKED**.

---

## 9. Using the vault

| Action | How |
|---|---|
| **Open** | Default code **12 - 5 - 30**. Turn the knob to start; count clicks from 0 for each number (clockwise +1, counter-clockwise −1, wraps 0↔99); **press** after each number. Correct → opening tune, servo unlocks |
| **Close** | Press the knob once → closing tune. There is no auto-lock: the vault stays open until the knob is pressed (or a remote lockout) |
| **Wrong code** | Long low beep. 3 in a row → **lockout 60 s** (LED blinks slowly) |
| **Tamper** | Hitting/shaking the KY-002 → siren, LED blinks fast. Clear it by entering the code at the vault (it stays locked) |
| **Stop an alarm** | Enter the code at the vault (stays locked), **or** press the Nucleo's black RESET button: the STM32 restarts and goes to LOCKED with the alarm cleared (logged as *Alarm cleared by reset*) |
| **Remote lockout** | Web: *Request lockout* (5 min) |
| **Change the code** | Web → *Device info → Vault code* (needs the current code; vault must be LOCKED) |
| **Reset everything** | STM32CubeProgrammer → Connect → **Full chip erase** → Run again in CubeIDE. Clears saved lockout/alarm and returns to the default code |

LED (green LD2): off = locked, on = entering/unlocked, slow blink = lockout, fast blink = alarm.

> **Security note:** by project-owner decision the web shows the live dial number, so anyone who can see the dashboard can follow a code as it is entered. There is **no remote unlock**.

---

## 10. Quick test

| # | Do | Expect |
|---|---|---|
| 1 | Turn the knob | Web: `ENTERING`, dial number follows (≈1 s delay) |
| 2 | Enter 12-5-30 | Opening tune, servo moves 90°, web `UNLOCKED` |
| 3 | Press the knob | Closing tune, web `LOCKED` |
| 4 | Shake the KY-002 | Siren, web red **TAMPER DETECTED**, tamper graph crosses the TRIGGER line |
| 5 | Press the Nucleo's black RESET button | Siren stops, web `LOCKED`, event *Alarm cleared by reset* |
| 6 | Shake again → alarm, then enter 12-5-30 | Alarm cleared, `LOCKED` |
| 7 | Unplug the ESP32 | Web shows **OFFLINE** within 30 s |

Full test lists: [Version_1/TESTING.md](Version_1/TESTING.md) (hardware) and [Version_2/README.md §6](Version_2/README.md#6-test-checklist-cloud) (cloud).

---

## 11. Troubleshooting

| Symptom | Fix |
|---|---|
| CubeIDE build fails after import | Make sure you imported `Version_1/STM32/Vault_V1` (the folder with `.project`), then *Project → Clean* and build again |
| COM port "Access denied" | Another program has the port open (Tera Term / monitor). Close it |
| Knob does nothing | In `UNLOCKED`/`LOCKOUT` turning is ignored on purpose. Otherwise check CLK→A0, DT→A1, loose Dupont wires |
| Board resets when the servo moves | Give the servo its own 5V supply (common GND) |
| Stuck in lockout/alarm after every reset | Saved in flash on purpose → Full chip erase |
| Web: "Firebase not configured" | `.env.local` missing/empty → fill it, restart `pnpm dev` |
| Web: stuck on "Checking administrator access…" / error after 10 s | `NEXT_PUBLIC_FIREBASE_DATABASE_URL` wrong, or `pnpm dev` not restarted after editing `.env.local` |
| Web: "Access denied … not listed as a vault administrator" | Your UID is not under `/admins`, or the value is the text `"true"` instead of boolean `true` |
| Web command: "Server Firebase credentials are not configured" | `FIREBASE_PRIVATE_KEY` incomplete (see the table in Part 6). The `pnpm dev` terminal prints the exact reason |
| ESP32: `[AUTH] sign-in FAILED (HTTP 400)` | Device email/password wrong, or Email/Password sign-in not enabled |
| ESP32: `Permission denied by Security Rules` | Rules not published (or outdated) → republish `database.rules.json`; check `devices/<uid> = "vault-01"` |
| ESP32: `HTTP 404` | `FIREBASE_DB_HOST` wrong |
| ESP32: `HTTP -1` / no Wi-Fi | 5 GHz or captive-portal Wi-Fi; use a 2.4 GHz hotspot |
| Command ends `FAILED / NO_ACK` | STM32 did not answer: check the UART wires PA9/PA10 and GND |
| `pnpm build` stops with a Next.js security advisory | The pinned `next@16.4.3` has a known advisory; `pnpm dev` still works. Upgrading Next.js is recommended |

---

## 12. Secrets — what never goes into git

These files hold credentials and are **git-ignored** (see the root [.gitignore](.gitignore)). Create them locally; never commit or share them:

| File | Holds |
|---|---|
| `web/.env.local` | Firebase server private key, web config |
| `Version_2/ESP32/vault_cloud/include/secrets.h` | Wi-Fi password, ESP32 device login |
| `DeviceTesting/ESP32_Test_file/wifi_test/include/secrets.h` | Wi-Fi password (test project) |
| `*firebase-adminsdk*.json` | Service-account key — keep it **outside** the repo |

Safe to commit: `.env.example`, `secrets.example.h`, `root_ca.h` (public certificates), `database.rules.json`.

If a secret is ever committed by mistake: **rotate it** (new service-account key, new device password, new Wi-Fi password) — deleting the commit is not enough.

---

## 13. Where to read more

| Document | Topic |
|---|---|
| [Version_1/README.md](Version_1/README.md) | Vault features, LED/sound guide |
| [Version_1/HOW_IT_WORKS.md](Version_1/HOW_IT_WORKS.md) | How the firmware works, module by module |
| [Version_1/WIRING.md](Version_1/WIRING.md) | Every pin + wiring safety |
| [Version_1/UART_PROTOCOL.md](Version_1/UART_PROTOCOL.md) | STM32 ↔ ESP32 messages |
| [Version_1/TESTING.md](Version_1/TESTING.md) | Hardware test procedure |
| [Version_1/STM32/CUBEMX_SETUP.md](Version_1/STM32/CUBEMX_SETUP.md) | Recreate the STM32 project from scratch |
| [Version_2/README.md](Version_2/README.md) | Cloud setup, data contract, cloud tests |
| [Plan/STATE_MACHINE.md](Plan/STATE_MACHINE.md) | State machine and design decisions |
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | Architecture and security rules |
| [web/README.md](web/README.md), [web/DESIGN.md](web/DESIGN.md) | Web structure and design system |
