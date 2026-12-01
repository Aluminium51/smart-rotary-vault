# Vault State Machine — STM32 (Proposal)

**Status:** Draft for team review. Not implemented. Open items were filled with recommended decisions (see §10 Decision Log). The team can still change any of them.

The STM32 owns this state machine. It is the only authority on physical vault state (see `docs/ARCHITECTURE.md`). The ESP32-S3 and the web app only receive state reports and send command *requests*.

## 1. Hardware Used

| Device | Pin | Role in the state machine |
|---|---|---|
| KY-040 rotary encoder | PA0/PA1 (TIM2 encoder), SW on PB5 | Combination entry, confirm number, manual lock |
| KY-002 vibration sensor | PA8 (EXTI) | Tamper input |
| KY-006 passive buzzer | PB4 (TIM3_CH1 PWM) | Feedback and alarm sound |
| SG90 micro servo | **PB6 / D10 (TIM4_CH1, 50 Hz PWM)** | Moves the latch: `LOCK` or `UNLOCK` position |
| ESP32-S3 | PA9/PA10 (USART1) | Sends reports up, receives command requests |

PB6 and TIM4 are unused in `DeviceTesting/STM32_Test_file/Test1/Test1.ioc`. The servo needs its own timer because the buzzer changes TIM3's frequency for each tone.

## 2. States

| State | Servo | Buzzer | Meaning |
|---|---|---|---|
| `BOOT` | Drive to LOCK | Off | Power-on initialization. Always ends in a locked position (fail-safe). |
| `LOCKED` | LOCK | Off | Idle and secure. Waiting for the user to start entering the combination. |
| `ENTERING` | LOCK | Click per number | User is entering the combination. |
| `UNLOCKED` | UNLOCK | OK tone on entry | Correct combination accepted. Door may be opened. |
| `LOCKOUT` | LOCK | ERROR tone on entry | Too many wrong attempts, or a remote lockout. Knob input is ignored. |
| `ALARM` | LOCK | Alarm pattern (silenced if commanded) | Tamper detected. Stays until cleared locally with the correct code. |

## 3. Diagram

```mermaid
stateDiagram-v2
    [*] --> BOOT
    BOOT --> LOCKED : init done, no saved lockout / servo LOCK
    BOOT --> LOCKOUT : saved lockout found in flash / servo LOCK, restart timer

    LOCKED --> ENTERING : knob turned
    ENTERING --> ENTERING : SW press / store number
    ENTERING --> UNLOCKED : last number correct / servo UNLOCK, OK tone, failed = 0
    ENTERING --> LOCKED : wrong code, failed < 3 / ERROR tone, failed++
    ENTERING --> LOCKOUT : wrong code, failed == 3 / ERROR tone
    ENTERING --> LOCKED : idle 10 s / discard numbers

    UNLOCKED --> LOCKED : SW press OR 15 s auto-relock / servo LOCK

    LOCKOUT --> LOCKED : lockout timer expired / failed = 0

    LOCKED --> ALARM : tamper
    ENTERING --> ALARM : tamper
    LOCKOUT --> ALARM : tamper
    ALARM --> ALARM : remote SILENCE / buzzer off, alarm stays
    ALARM --> ALARM : wrong code / failed++, block knob 60 s at 3
    ALARM --> LOCKED : correct code entered locally / buzzer off, failed = 0

    LOCKED --> LOCKOUT : remote LOCKOUT (5 min)
    ENTERING --> LOCKOUT : remote LOCKOUT (5 min) / discard numbers
    UNLOCKED --> LOCKOUT : remote LOCKOUT (5 min) / servo LOCK first
```

## 4. Transition Table

| # | From | Event | Guard | Action | To |
|---|---|---|---|---|---|
| 1 | `BOOT` | Init finished | No saved lockout | Servo → LOCK, report `BOOT_OK` | `LOCKED` |
| 1b | `BOOT` | Init finished | Saved lockout in flash | Servo → LOCK, restart lockout timer from the full duration, report `LOCKOUT` | `LOCKOUT` |
| 2 | `LOCKED` | Knob turned | — | Clear number buffer, start entry timer. (A press without turning is ignored, so it never counts as a wrong code.) | `ENTERING` |
| 3 | `ENTERING` | SW press | Numbers < 3 | Store current dial number, click tone | `ENTERING` |
| 4 | `ENTERING` | SW press on 3rd number | Code correct | Servo → UNLOCK, OK tone, `failed = 0`, report `UNLOCK_OK` | `UNLOCKED` |
| 5 | `ENTERING` | SW press on 3rd number | Code wrong, `failed + 1 < 3` | ERROR tone, `failed++` (saved to flash), report `AUTH_FAIL` | `LOCKED` |
| 6 | `ENTERING` | SW press on 3rd number | Code wrong, `failed + 1 == 3` | ERROR tone, start 60 s lockout (saved to flash), report `LOCKOUT` | `LOCKOUT` |
| 7 | `ENTERING` | No input for 10 s | — | Discard numbers (does **not** count as a failure) | `LOCKED` |
| 8 | `UNLOCKED` | SW press or 15 s auto-relock | — | Servo → LOCK, report `LOCKED` | `LOCKED` |
| 9 | `LOCKOUT` | Lockout timer expired | — | `failed = 0`, clear flash record, report `LOCKOUT_END` | `LOCKED` |
| 10 | `LOCKED`, `ENTERING`, `LOCKOUT` | Tamper detected | Tamper not masked | Alarm on, report `TAMPER` | `ALARM` |
| 11 | `ALARM` | Remote `SILENCE` | Command valid | Buzzer off, report `EXECUTED`. **Alarm is not cleared.** | `ALARM` |
| 11b | `ALARM` | Tamper detected | Alarm was silenced | Buzzer on again, report `TAMPER` | `ALARM` |
| 11c | `BOOT` | Init finished | Saved alarm in flash | Restore `ALARM` **silenced** (RESET stops the sound); report `ALARM_RESTORED`, `ALARM_SILENCED` | `ALARM` |
| 12 | `ALARM` | Correct code entered locally | Knob not blocked | Buzzer off, `failed = 0`, report `ALARM_CLEARED`. Servo **stays locked**. | `LOCKED` |
| 12b | `ALARM` | Wrong code entered locally | Knob not blocked | ERROR tone, `failed++`. At 3 failures, ignore the knob for 60 s (alarm keeps sounding). | `ALARM` |
| 13 | `LOCKED`, `ENTERING` | Remote `LOCKOUT` | Command valid | Discard numbers, start 5 min lockout (saved to flash), report `EXECUTED` | `LOCKOUT` |
| 14 | `UNLOCKED` | Remote `LOCKOUT` | Command valid | Servo → LOCK, then as #13 | `LOCKOUT` |

Any event not listed for a state is ignored. Any remote command not allowed in the current state is **rejected** with a reason code (for example `SILENCE` while not in `ALARM`, or `LOCKOUT` while already in `LOCKOUT` or `ALARM`).

## 5. Parameters

All timing values are starting points to tune during hardware testing.

| Name | Value | Notes |
|---|---|---|
| Dial range | 0–99, wraps around | Matches the web dashboard dial (`/ 100`). 1 knob click = 1 number. There is no display, so the dial **restarts at 0 for each number** and a short tick sounds per click: each number is "how many clicks from 0". |
| `CODE_LEN` | 3 numbers | Classic safe style: turn to a number, press SW to confirm. |
| Direction rule | Not required | Any turning direction is accepted. Simpler to use and to test. |
| `MAX_ATTEMPTS` | 3 | Matches the web mock (lockout after 3 failures). |
| `ENTRY_TIMEOUT` | 10 s | Idle time before a partial entry is discarded. |
| `LOCKOUT_TIME` (local) | 60 s | After 3 wrong codes. Long enough to slow guessing, short enough for a demo. |
| `REMOTE_LOCKOUT_TIME` | 5 min | Admin-requested lockout. Ends only by timer; there is no remote "end lockout" command. |
| `AUTO_RELOCK` | 15 s | No door sensor exists, so the latch closes on time only. |
| SW press | any length | Manual lock from `UNLOCKED`. Changed from a 1 s long-press after hardware testing: a single press is simpler and needs no timing. The button fires once on press-down. |
| Tamper trigger | ≥ 3 edges within 500 ms | KY-002 is noisy. A single edge should not trigger an alarm. |
| Tamper mask | 700 ms after each servo move | The servo's own vibration can trigger KY-002. |
| Alarm pattern | Rising sweep 1.5→3 kHz (6×40 ms), fast warble (4×70 ms), 120 ms gap | Buzzer is limited to 10% duty and ≤ 300 ms per beep (no resistor). |
| Servo angles | LOCK ≈ 0°, UNLOCK ≈ 90° | Final angles depend on the latch build. Measure during the `TEST_SG90` test. |

## 6. Remote Command Rules

- Only two remote commands exist (matching `web/src/types/vault.ts`): `LOCKOUT` and `SILENCE`.
- **There is no remote unlock.** Unlocking is only possible with the local combination.
- Every command carries a unique command ID. The STM32 remembers the last 8 IDs and ignores duplicates, so a repeated message cannot cause a second transition.
- Expired commands are dropped before execution. The STM32 has no real-time clock, so the ESP32 (which has NTP time) checks expiry. Dropping a command is always the safe side, so this does not move a security decision away from the STM32.
- The STM32 replies to every command with `EXECUTED` or `REJECTED` plus a reason. The web app shows success only after `EXECUTED`.

## 7. Reports Sent to the ESP32

On every state change the STM32 sends: new state, failed-attempt count, tamper flag, alarm-silenced flag, and the event that caused it.

**The dial position is never sent.** Watching the position in real time would reveal the combination to anyone who can read the database. While in `ENTERING`, the report only says how many numbers have been entered (for example `2/3`).

This means the web dashboard's live rotary dial must change (for example to an entry-progress indicator). That is a separate web task and a change to the shared data contract (`position` and `direction` in `VaultTelemetry`).

## 8. Lockout Persistence (Flash)

Without persistence, pulling the power would end a lockout early, which is an easy attack. So the lockout survives a reset:

- The failed-attempt count and the current protected state (none / local lockout / remote lockout / **alarm**) are stored. An alarm also survives a reset, and if the count is already at 3 the knob stays blocked when the alarm is restored.
- These values are stored in the **last flash sector (sector 7, 128 KB, at `0x08060000`)**. Version 1 checks at boot that the program image ends before this sector and disables storage if it does not (the program is far smaller than 384 KB), so the generated linker script does not need editing.
- Records are appended one after another in the sector. The sector is erased only when full, which keeps flash wear and erase delays low.
- The STM32 has no clock that survives power-off, so on boot a saved lockout **restarts from its full duration** (row 1b). This is stricter than the original, which is the safe side.
- **Implementation priority:** build the core state machine first and add persistence after it works.

## 9. Known Limitations

- **No door sensor.** The STM32 cannot tell whether the door is actually open or closed, only where it moved the servo.
- **Servo position is not measured.** The SG90 gives no feedback, so "locked" means "the servo was commanded to the lock position".
- **Tamper is ignored in `UNLOCKED`.** Opening the door and moving the servo cause vibration, and the vault is already open to the authorized user. Tamper detection resumes as soon as the vault relocks.
- **The combination is set in firmware.** Changing the code needs a re-flash. A change-code feature is out of scope for now.

## 10. Decision Log

Filled in as recommendations on 2026-12-01. Change any row if the team disagrees.

| Topic | Decision | Reason |
|---|---|---|
| Servo pin | PB6 / D10, TIM4_CH1 | Free in the `.ioc`; TIM3 is busy with the buzzer. |
| Code length | 3 numbers (0–99) | Familiar safe style, 1,000,000 combinations. |
| Direction rule | Not required | Simpler UX and firmware; the 3-try lockout already limits guessing. |
| Local lockout | 60 s | Demo-friendly but still slows guessing. |
| Remote lockout | 5 min, timer only | Gives the admin a meaningful block without adding new commands. |
| Wrong codes in `ALARM` | Count toward lockout; at 3, knob blocked 60 s and alarm continues | Stops guessing while the alarm is active; the alarm is never hidden by a lockout. |
| Dial position telemetry | ~~Never sent~~ **Changed 2026-12-01 by the project owner: sent live (`DL`) and shown on the web** | Owner wants the number and animation on the dashboard. Accepted risk: the code can be followed while it is entered. |
| Lockout after reset | Persisted in flash, restarts full duration | Stops "pull the power" bypass. |
| Tamper while `UNLOCKED` | Ignored | No door sensor; door and servo movement would cause false alarms. |

## 11. Next Steps

1. Team reviews this file and the decision log.
2. Add and test a `TEST_SG90` mode in `DeviceTesting/` (PB6, TIM4 at 50 Hz, measure LOCK/UNLOCK angles, check power).
3. Define the UART message format (states, events, command IDs, `EXECUTED`/`REJECTED`).
4. Implement the state machine in `firmware/stm32/`, then add flash persistence.
5. Web task: replace the live dial position with entry progress.
