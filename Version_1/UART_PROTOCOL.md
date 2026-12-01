# UART Protocol — STM32 ↔ ESP32-S3 (Version 1)

**Status:** Proposed by Version 1. Not yet agreed as the final shared contract (`docs/ARCHITECTURE.md` still lists it as undecided). The web/Firebase side must be agreed before Version 2 uses it.

## 1. Link Settings

| Setting | Value |
|---|---|
| STM32 port | USART1 — PA9 (TX), PA10 (RX) |
| ESP32-S3 port | UART1 — GPIO17 (TX), GPIO18 (RX) |
| Format | 115200 baud, 8N1, no flow control |

## 2. Frame Format

Every message is one line of ASCII text:

```text
$<payload>*<checksum>\n
```

- `<payload>` is comma-separated fields. No commas or `*` inside a field.
- `<checksum>` is the XOR of every byte of `<payload>`, written as 2 uppercase hex digits.
- Maximum line length: 80 characters.
- Lines with a wrong checksum, wrong format or unknown type are **dropped**.

## 3. STM32 → ESP32

### `ST` — Status

Sent on **every change** and as a **heartbeat every 5 s**. If the ESP32 hears nothing for 12 s, it treats the STM32 as offline.

```text
ST,<state>,<failed>,<alarm>,<silenced>,<entry>,<remaining_s>
```

| Field | Values | Meaning |
|---|---|---|
| `state` | `LOCKED`, `ENTERING`, `UNLOCKED`, `LOCKOUT`, `ALARM` | Current state |
| `failed` | 0–3 | Wrong codes in a row |
| `alarm` | 0 / 1 | 1 while in `ALARM` |
| `silenced` | 0 / 1 | 1 if the alarm sound was silenced remotely |
| `entry` | 0–3 | How many numbers have been entered so far. **Never the numbers themselves.** |
| `remaining_s` | seconds | Time left in a lockout or a blocked knob, otherwise 0 |

The dial position is not part of `ST`; it is sent separately in `DL` (see below).

### `DL` — Live dial

Sent when the dial number changes (at most every 100 ms) and once with `IDLE` after the knob is still for 0.6 s.

```text
DL,<position 0-99>,<CW|CCW|IDLE>
```

**Accepted risk (project owner decision, 2026-12-01):** this reveals the numbers while a code is entered. The `ST` message still never contains the code.

### `VB` — Vibration samples (tamper graph)

Sent once per second with 4 samples of 250 ms each.

```text
VB,<threshold>,<window_ms>,<period_ms>,<s1>,<s2>,<s3>,<s4>
e.g. VB,3,500,250,0,2,1,0
```

| Field | Meaning |
|---|---|
| `threshold`, `window_ms` | The tamper rule: alarm when ≥ `threshold` pulses arrive within `window_ms` (from `vault_config.h`) |
| `period_ms` | Length of one sample |
| `s1..s4` | KY-002 pulses counted in each sample (0–99). A sample in which a tamper burst was confirmed reports at least `threshold`, because counting stops while the input is masked |

### `EV` — Event

Sent once when something happens.

```text
EV,<name>
```

| Event | When |
|---|---|
| `BOOT` | STM32 started |
| `ENTRY_START` | User started entering a code |
| `ENTRY_TIMEOUT` | Entry dropped after 10 s without input |
| `UNLOCK_OK` | Correct code, vault unlocked |
| `AUTH_FAIL` | Wrong code |
| `RELOCKED` | Vault locked again (knob press or auto-relock) |
| `LOCKOUT_START` | 3 wrong codes → 60 s lockout |
| `REMOTE_LOCKOUT` | Remote `LOCKOUT` command executed → 5 min lockout |
| `LOCKOUT_RESTORED` | Lockout restored from flash after a reset |
| `LOCKOUT_END` | Lockout finished |
| `TAMPER` | Tamper detected (alarm on, or re-sounded after silence) |
| `ALARM_RESTORED` | Alarm restored from flash after a reset (followed by `ALARM_SILENCED`: a reset silences the sound) |
| `ALARM_SILENCED` | Alarm sound stopped by remote `SILENCE` or by a reset |
| `ALARM_CLEARED` | Correct code entered during alarm; alarm off, still locked |
| `ENTRY_BLOCKED` | 3 wrong codes during alarm; knob blocked 60 s |
| `ENTRY_UNBLOCKED` | Knob block finished |
| `CODE_CHANGED` | New code verified and saved to flash |

### `ACK` — Command answer

```text
ACK,<command_id>,<EXECUTED|REJECTED>,<reason>
```

| Reason | Meaning |
|---|---|
| `OK` | Executed |
| `ALREADY_LOCKOUT` | `LOCKOUT` rejected: already in lockout |
| `IN_ALARM` | `LOCKOUT` rejected: vault is in alarm (already locked) |
| `NOT_IN_ALARM` | `SILENCE` rejected: no alarm |
| `BUSY` | Rejected during boot |
| `NOT_LOCKED` | `CODE` rejected: vault not in `LOCKED` |
| `WRONG_CODE` | `CODE` rejected: current code wrong (counted as a failed attempt; 3 → lockout) |
| `STORE_FAILED` | `CODE` rejected: flash write failed, old code still active |

## 4. ESP32 → STM32

### `CMD` — Command request

```text
CMD,<command_id>,<LOCKOUT|SILENCE>
CMD,<command_id>,CODE,<current a-b-c>,<new a-b-c>
```

- `CODE` changes the vault code. Each number is 0–99, e.g. `CMD,C-1,CODE,12-5-30,7-42-3`. The STM32 accepts it only in `LOCKED` and only if the **current** code is right. The new code is saved in flash sector 6 and survives power loss. Codes are never printed or echoed back.

- `command_id`: 1–24 characters, only `A–Z a–z 0–9 - _`. Must be unique per command.
- **There is no unlock command.**
- If the STM32 receives an ID it has seen in its last 8 commands, it **does not run it again**. It just resends the original `ACK`.
- The ESP32 shows a command as done **only after** an `ACK ... EXECUTED`. With no answer within 5 s, the result is shown as **UNKNOWN**.

## 5. Examples

```text
STM32 -> ESP32   $ST,LOCKED,0,0,0,0,0*3D
STM32 -> ESP32   $EV,UNLOCK_OK*74
STM32 -> ESP32   $EV,TAMPER*20

ESP32 -> STM32   $CMD,C-1A2B3C4D,LOCKOUT*61
STM32 -> ESP32   $ACK,C-1A2B3C4D,EXECUTED,OK*14
STM32 -> ESP32   $ST,LOCKOUT,0,0,0,0,300*71

ESP32 -> STM32   $CMD,C-55AA0F01,SILENCE*08
STM32 -> ESP32   $ACK,C-55AA0F01,REJECTED,NOT_IN_ALARM*73
```
