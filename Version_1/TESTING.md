# Testing — Smart Rotary Vault Version 1

Do the rounds **in order**. Each round tells you what to do, what you should see and hear, and the COM3 lines to look for.

Default code: **12 - 5 - 30** (clicks clockwise from 0, press after each number).

---

## 0. Preparation

### 0.1 Hardware
- Wire everything as in [WIRING.md](WIRING.md). **Unplug USB before changing wires.**
- Servo on a separate 5V supply? Then its GND **must** also go to the Nucleo GND.
- Mount the KY-002 so it does not touch the servo or the knob.

### 0.2 Load the latest firmware
1. CubeIDE: right-click **Vault_V1** → **Refresh** (F5) → `Project → Build Project` → `0 errors`.
2. `Run → Run As → STM32 C/C++ Application`.
3. **Start clean:** STM32CubeProgrammer → **Connect** → **Full chip erase** → **Disconnect**, then **Run** again in CubeIDE. This clears saved lockouts and alarms from earlier tests.

### 0.3 Open two monitors

| Window | How | Shows |
|---|---|---|
| **COM3** (STM32) | Tera Term or the CubeIDE serial console, COM3, 115200 | Everything the STM32 does |
| **ESP32** | `C:\Users\NIHKOOL\.platformio\penv\Scripts\pio.exe device monitor` in `ESP32\vault_bridge` | Status, events, command answers |

Press the Nucleo's black **RESET** button. COM3 should show:
```text
[VAULT] Smart Rotary Vault V1 boot, SYSCLK=84000000 Hz
[SERVO] LOCK (500 us)
[VAULT] restored failed=0 kind=0
[VAULT] event BOOT
[VAULT] BOOT -> LOCKED
```
The ESP32 should show `[BRIDGE] STM32 link UP` and `[STATUS] state=LOCKED failed=0 ...`

If it says `restored failed=… kind=…` with non-zero numbers, do the Full chip erase from step 0.2.

---

## Round 1 — Knob and unlock

| # | Do | Expected | Pass |
|---|---|---|---|
| 1.1 | **Press** the knob without turning | COM3: `[VAULT] locked - turn the knob to start a code`. Nothing else happens. | ☐ |
| 1.2 | Turn **1 click clockwise** | Tick, LED **on**. COM3: `LOCKED -> ENTERING`, `[DIAL] number 1: 1` | ☐ |
| 1.3 | Turn 1 click **counter-clockwise** | `[DIAL] number 1: 0` | ☐ |
| 1.4 | Turn to **12** → press | Click sound. `number 1/3 entered` | ☐ |
| 1.5 | Turn to **5** → press | `number 2/3 entered` | ☐ |
| 1.6 | Turn to **30** → press | Two beeps, **servo turns**. COM3: `[SERVO] UNLOCK (1500 us)`, servo swings **90°**, `ENTERING -> UNLOCKED`, `event UNLOCK_OK`. ESP32: `[EVENT] UNLOCK_OK` | ☐ |
| 1.7 | **Press** the knob once | Click, **servo turns back**. COM3: `[SERVO] LOCK (500 us)`, `UNLOCKED -> LOCKED`, `event RELOCKED` | ☐ |
| 1.8 | Unlock again (12-5-30), then **don't touch anything for 20 s** | After 15 s: servo turns back by itself, `event RELOCKED` | ☐ |

**If 1.7 or 1.8 prints `[SERVO] LOCK (500 us)` but the servo does not move**, the firmware is working and the problem is the servo: power, common GND, or the angle. Try `VAULT_SERVO_LOCK_DEG 10U` in `vault_config.h`, then rebuild.

---

## Round 2 — Wrong codes and lockout

| # | Do | Expected | Pass |
|---|---|---|---|
| 2.1 | Enter a wrong code: turn **1** → press, **1** → press, **1** → press | Long low beep. `event AUTH_FAIL`. ESP32 status `failed=1` | ☐ |
| 2.2 | Turn 1 click, then wait **10 s** | `event ENTRY_TIMEOUT`, `ENTERING -> LOCKED`. failed is **still 1** | ☐ |
| 2.3 | Enter 2 more wrong codes | `event LOCKOUT_START`, LED **slow blink**. ESP32: `state=LOCKOUT ... remaining=60s` | ☐ |
| 2.4 | Turn and press the knob | Nothing happens (knob ignored) | ☐ |
| 2.5 | Press the black **RESET** button | After boot: `event LOCKOUT_RESTORED`, still LOCKOUT, 60 s starts again | ☐ |
| 2.6 | Wait until the lockout ends | `event LOCKOUT_END`, LED off, failed back to 0 | ☐ |
| 2.7 | Enter the correct code | Unlocks normally → press to relock | ☐ |

---

## Round 3 — Tamper alarm

| # | Do | Expected | Pass |
|---|---|---|---|
| 3.1 | Vault LOCKED. **Tap or shake the KY-002** | Siren, LED **fast blink**. COM3: `[TAMPER] detected`, `LOCKED -> ALARM`, `event TAMPER` | ☐ |
| 3.2 | Press the knob without turning | `[VAULT] alarm - turn the knob to enter the code` (ignored) | ☐ |
| 3.3 | Enter a wrong code | Error beep, `AUTH_FAIL`, siren continues | ☐ |
| 3.4 | Press **RESET** | After boot: `event ALARM_RESTORED`, `alarm restored SILENCED by reset`. **No sound**, LED still fast blink, ESP32 status `alarm=1 silenced=1` | ☐ |
| 3.4b | Shake the KY-002 | Siren plays again, `event TAMPER`, `silenced=0` | ☐ |
| 3.5 | Enter **12-5-30** | `event ALARM_CLEARED`, `ALARM -> LOCKED`. Siren stops. **Servo stays locked** | ☐ |
| 3.6 | Enter 12-5-30 again | Now it unlocks → press to relock | ☐ |
| 3.7 | Unlock, then shake the KY-002 while UNLOCKED | No alarm (ignored while open) | ☐ |
| 3.8 | During 1.6/1.7, watch for false alarms from the servo | Either no `[TAMPER]` line, or `[TAMPER] detected - ignored (servo moving)` | ☐ |

---

## Round 4 — Remote commands (ESP32 monitor)

Type each command and press **Enter**.

| # | Do | Expected | Pass |
|---|---|---|---|
| 4.1 | `status` | `[STATUS] link=UP state=LOCKED ...` | ☐ |
| 4.2 | `silence` while LOCKED | `[CMD] SILENCE C-xxxxxxxx -> REJECTED (NOT_IN_ALARM)` | ☐ |
| 4.3 | Shake KY-002 → alarm. Then `silence` | `-> EXECUTED (OK)`. Siren stops, LED **still fast blink**, `event ALARM_SILENCED`, status `silenced=1` | ☐ |
| 4.4 | Shake KY-002 again | Siren starts again, `event TAMPER`, `silenced=0` | ☐ |
| 4.5 | `lockout` during the alarm | `-> REJECTED (IN_ALARM)` | ☐ |
| 4.6 | Clear the alarm with 12-5-30. Then `lockout` | `-> EXECUTED (OK)`, `event REMOTE_LOCKOUT`, status `remaining=300s` | ☐ |
| 4.7 | `lockout` again | `-> REJECTED (ALREADY_LOCKOUT)` | ☐ |
| 4.8 | Unlock the vault (after the lockout ends or after a Full chip erase), then `lockout` | Servo **locks immediately**, `EXECUTED` | ☐ |

---

## Round 5 — Link failures

| # | Do | Expected | Pass |
|---|---|---|---|
| 5.1 | Unplug the PA9 → GPIO18 wire for 15 s | ESP32: `[BRIDGE] STM32 link LOST (no status for 12 s)` | ☐ |
| 5.2 | Type `lockout` while the link is lost | `[CMD] STM32 offline - command NOT sent` | ☐ |
| 5.3 | Plug the wire back | `[BRIDGE] STM32 link UP` within 5 s | ☐ |
| 5.4 | Unplug PA10 → GPIO17, type `silence` | After 5 s: `TIMEOUT: no answer. Result UNKNOWN` | ☐ |
| 5.5 | The vault keeps working with the ESP32 unplugged | Code entry, lockout and alarm all still work | ☐ |

---

## Troubleshooting

| Problem | Check |
|---|---|
| Turning the knob prints nothing | Look at COM3 for the state. In `UNLOCKED` or `LOCKOUT` turning is ignored on purpose. Otherwise check CLK→A0 and DT→A1 wires |
| Press does nothing in LOCKED | Expected. Turn first |
| Unexpected lockout | Each 3rd press checks the code. Miscounted clicks = wrong code. Watch the `[DIAL]` lines while learning |
| `[SERVO]` line printed, but servo doesn't move | Servo power / common GND / angle (see WIRING.md §3) |
| Board resets when the servo moves | The servo is drawing too much current from the Nucleo: use a separate 5V supply |
| Alarm triggers by itself | The KY-002 is touching something that vibrates. Move it, or raise `VAULT_TAMPER_MIN_EDGES` |
| Stuck in lockout / alarm after every reset | Saved in flash on purpose. Use **Full chip erase** |
| ESP32 never says `link UP` | TX/RX crossed? Common GND? STM32 running? |
| COM3 "Access denied" | Another program has COM3 open; close it |

---

## Results Template

Copy this into your report:

```text
Date:            ____-__-__     Tester: __________
Firmware:        Vault_V1 (Version_1)
Round 1 (unlock):      __/8 pass
Round 2 (lockout):     __/7 pass
Round 3 (alarm):       __/8 pass
Round 4 (commands):    __/8 pass
Round 5 (link):        __/5 pass
Notes:
```
