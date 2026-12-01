# Smart Rotary Vault — Version 1

Version 1 is the **complete offline vault**: the STM32 runs the full security state machine with all hardware, and the ESP32-S3 acts as a **UART bridge** you control from the serial monitor.

Wi-Fi, Firebase and the web dashboard connection are **not** part of Version 1 (see §5).

| File | Content |
|---|---|
| [HOW_IT_WORKS.md](HOW_IT_WORKS.md) | How the system and the code work, step by step |
| [TESTING.md](TESTING.md) | Full test procedure with expected output |
| [WIRING.md](WIRING.md) | Every pin to connect and what to check when wiring |
| [UART_PROTOCOL.md](UART_PROTOCOL.md) | Messages between the STM32 and the ESP32 |
| [STM32/CUBEMX_SETUP.md](STM32/CUBEMX_SETUP.md) | Click-by-click STM32CubeMX setup |
| [../Plan/STATE_MACHINE.md](../Plan/STATE_MACHINE.md) | State machine design and decisions |
| `STM32/Vault_V1/` | STM32CubeIDE project (the one you build and flash) |
| `STM32/app/` | Backup copy of the vault code files (`vault_*.c/.h`) |
| `ESP32/vault_bridge/` | ESP32-S3 PlatformIO project |

---

## 1. What the Vault Can Do

### 1.1 Unlock with a rotary combination
- The combination is **3 numbers**, each from 0 to 99. The default is `12 - 5 - 30` (`VAULT_CODE` in `vault_config.h`). In Version 2 it can be changed from the web; the new code is kept in flash and replaces the default until a **Full chip erase**.
- **Turn the knob to start.** Pressing the knob on a locked vault does nothing, so accidental presses never count as wrong codes.
- Each number is counted **in knob clicks from 0**:
  - clockwise = +1, counter-clockwise = −1
  - it wraps around: 1 click counter-clockwise from 0 gives 99
- You hear a short **tick** for every click, so you can count without a screen.
- **Press the knob** to confirm each number. The dial goes back to 0 for the next number.
- After the 3rd press:
  - **Correct:** two short beeps, the servo turns to UNLOCK, the green LED stays on.
  - **Wrong:** one long low beep, and the vault stays locked.
- If you stop for **10 seconds** in the middle, the partial entry is thrown away. This does not count as a wrong try.

**Example with code 12-5-30:**
1. Turn clockwise 12 clicks → press.
2. Turn clockwise 5 clicks → press.
3. Turn clockwise 30 clicks → press → vault opens.

### 1.2 Relock
- **Press the knob once**, or
- wait **15 seconds**, and the vault locks itself (auto-relock).

### 1.3 Wrong-code protection (lockout)
- After **3 wrong codes in a row**, the vault enters **LOCKOUT for 60 seconds**. The knob is ignored, and the LED blinks slowly.
- A correct code resets the wrong-code counter to 0.

### 1.4 Tamper alarm
- The KY-002 vibration sensor detects hitting, shaking or forcing the vault. This works in the LOCKED, ENTERING and LOCKOUT states.
- What happens: the vault goes to **ALARM**, the buzzer plays an aggressive siren (rising sweep + fast warble), the LED blinks fast, and the servo stays locked.
- **Only the correct code entered at the vault clears the alarm.** Clearing the alarm does **not** unlock the vault; you must enter the code again to open it.
- Wrong codes during the alarm also count. After 3, the knob is blocked for 60 s while the alarm keeps sounding.
- Tamper is ignored while UNLOCKED (opening the door shakes the vault), and for 0.7 s after every servo move.

### 1.5 Remote commands (through the ESP32)
Type these in the ESP32 serial monitor:

| Command | What it does | Accepted when |
|---|---|---|
| `lockout` | Locks the vault (if open) and blocks the knob for **5 minutes** | LOCKED, ENTERING, UNLOCKED |
| `silence` | Stops the alarm **sound**. The alarm itself stays active until the code is entered. | ALARM |
| `status` | Shows the last status from the STM32 | always |

- **There is no remote unlock.** The vault can only be opened with the knob.
- Every command gets a unique ID. The STM32 answers **EXECUTED** or **REJECTED** with a reason, and the ESP32 only shows success after that answer.
- If the same command ID arrives twice, it is not run twice.
- If the vault is attacked again after `silence`, the alarm sounds again.

### 1.6 Survives power loss
- **Lockout**, **alarm** and the **wrong-code count** are saved in STM32 flash.
- Pulling the power cable does **not** end a lockout or an alarm. After a reset, the lockout starts again from its full time.
- **RESET (black button) silences the alarm sound**, but the vault stays in ALARM: locked, LED fast blink, code needed to clear it. If the tamper sensor fires again, the siren plays again.
- On every boot the servo first moves to LOCK (fail-safe).

### 1.7 Status reporting
- The STM32 sends its status to the ESP32 on every change, plus a heartbeat every 5 s.
- The ESP32 shows **STM32 link LOST** after 12 s of silence and refuses to send commands while the link is down.
- The stored code is **never** sent. The live dial number is sent (`DL`) for the web display. Project owner decision 2026-12-01: this lets anyone watching the dashboard follow a code while it is entered.

### 1.8 LED and sound guide

| LD2 (green LED on the Nucleo) | Meaning |
|---|---|
| Off | LOCKED |
| On | ENTERING or UNLOCKED |
| Slow blink (1 Hz) | LOCKOUT |
| Fast blink (4 Hz) | ALARM |

| Sound | Meaning |
|---|---|
| Very short tick | One knob click |
| Short click | Number confirmed / relocked |
| Two short beeps | Correct code |
| One long low beep | Wrong code / lockout |
| Rising sweep + fast warble | Tamper alarm |

All pitches can be changed in `vault_config.h` (`VAULT_TONE_..._HZ`).

---

## 2. Set Up the STM32 Project

The project in `STM32/Vault_V1` is **already set up** and contains the vault code. Normally you only build and run it:

1. CubeIDE: right-click **Vault_V1** → **Refresh** (F5) → `Project → Build Project` → expect `0 errors`.
2. `Run → Run As → STM32 C/C++ Application`.
3. Serial terminal on **COM3, 115200** → press the black **RESET** button.

Expected output:
```text
[VAULT] Smart Rotary Vault V1 boot, SYSCLK=84000000 Hz
[SERVO] LOCK (500 us)
[VAULT] restored failed=0 kind=0
[VAULT] event BOOT
[VAULT] BOOT -> LOCKED
```

**Recreating the project from scratch** (new PC, or after deleting it):
1. Follow [STM32/CUBEMX_SETUP.md](STM32/CUBEMX_SETUP.md) and import it into CubeIDE.
2. Copy `STM32/app/Inc/*.h` → `Vault_V1/Core/Inc/` and `STM32/app/Src/*.c` → `Vault_V1/Core/Src/`.
3. In `Core/Src/main.c`, add 3 lines **only inside the USER CODE blocks**:

   ```c
   /* USER CODE BEGIN Includes */
   #include "vault_app.h"
   /* USER CODE END Includes */

   /* USER CODE BEGIN 2 */
   Vault_Init();
   /* USER CODE END 2 */

   /* USER CODE BEGIN 3 */
   Vault_Loop();
   /* USER CODE END 3 */
   ```

## 3. Set Up the ESP32 Bridge

`pio` is not on the normal Command Prompt PATH on the development PC, so use the full path (or the PlatformIO terminal in VS Code):

```bat
cd C:\Year3-1\Embedded\Project\smart-rotary-vault\Version_1\ESP32\vault_bridge
C:\Users\NIHKOOL\.platformio\penv\Scripts\pio.exe run -t upload
C:\Users\NIHKOOL\.platformio\penv\Scripts\pio.exe device monitor
```

Expected output when the STM32 is running:
```text
[BRIDGE] STM32 link UP
[STATUS] state=LOCKED failed=0 alarm=0 silenced=0 entry=0/3 remaining=0s
```

## 4. Before the Demo
- Change `VAULT_CODE` in `vault_config.h`.
- Set `VAULT_DEBUG_DIAL` to `0`. Otherwise COM3 prints the dial numbers you turn.
- Tune `VAULT_SERVO_LOCK_DEG` / `VAULT_SERVO_UNLOCK_DEG` on the real latch.
- Clear test lockouts/alarms: STM32CubeProgrammer → **Full chip erase**, then Run again.

## 5. Not in Version 1 (next version)
- Wi-Fi + Firebase upload of status and events from the ESP32 (needs the Firebase project host and authentication).
- Receiving commands from the web dashboard (needs authentication, Firebase schema and security rules).
- Changing the code at the vault itself (it can be changed from the web in Version 2).
- Door-open sensor and real servo position feedback (hardware does not have them).

## 6. Verification Status (2026-12-01)
- STM32: project builds in CubeIDE and runs on the Nucleo. Latest code changes compile with `-Wall -Wextra`, 0 warnings; **rebuild and re-flash needed** to load them.
- ESP32: bridge uploaded; `STM32 link UP` and status messages confirmed on hardware.
- Confirmed on hardware: knob entry, unlock, wrong code → lockout, lockout/alarm restored after reset, tamper alarm.
- Not yet confirmed: relock by press, auto-relock with the servo physically moving back, `silence` / `lockout` commands. See [TESTING.md](TESTING.md).
