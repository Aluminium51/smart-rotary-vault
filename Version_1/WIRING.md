# Wiring — Smart Rotary Vault Version 1

Board: **STM32 Nucleo-F411RE**. Pins are the same as the passed tests in `DeviceTesting/`, plus the new SG90 servo on **D10 (PB6)**.

## 1. Full Pin Table

| Device | Device pin | Connect to (Nucleo) | MCU pin | STM32 function |
|---|---|---|---|---|
| **KY-040** rotary encoder | `CLK` | A0 | PA0 | TIM2_CH1 (encoder) |
| | `DT` | A1 | PA1 | TIM2_CH2 (encoder) |
| | `SW` | D4 | PB5 | GPIO input, pull-up |
| | `+` | **3V3** | — | power |
| | `GND` | GND | — | ground |
| **KY-002** vibration sensor | `S` | D7 | PA8 | EXTI8, both edges, pull-up |
| | middle pin (`+`) | **3V3** | — | power |
| | `-` | GND | — | ground |
| **KY-006** passive buzzer | `S` | D5 | PB4 | TIM3_CH1 PWM |
| | middle pin | not connected | — | — |
| | `-` | GND | — | ground |
| **SG90** micro servo | Orange (signal) | **D10** | **PB6** | **TIM4_CH1 PWM, 50 Hz** |
| | Red (power) | **5V** (see §3) | — | power |
| | Brown (ground) | GND | — | ground |
| **ESP32-S3** N16R8 | GPIO18 (RX) | D8 | PA9 | USART1_TX |
| | GPIO17 (TX) | D2 | PA10 | USART1_RX |
| | GND | GND | — | **common ground (required)** |

Used on the Nucleo itself (no wiring):

| Part | Pin | Use |
|---|---|---|
| LD2 green LED | PA5 | State light (see README) |
| ST-LINK USB | PA2 / PA3 (USART2) | Debug console, COM3, 115200 |

## 2. Diagram

```text
                    NUCLEO-F411RE
                 +-----------------+
 KY-040 CLK ---- | A0  (PA0)       |
 KY-040 DT  ---- | A1  (PA1)       |
 KY-040 SW  ---- | D4  (PB5)       |
 KY-006 S   ---- | D5  (PB4)       |
 KY-002 S   ---- | D7  (PA8)       |
 SG90 orange --- | D10 (PB6)       |
 ESP32 GPIO18 -- | D8  (PA9)  TX   |
 ESP32 GPIO17 -- | D2  (PA10) RX   |
                 |                 |
 KY-040 +, KY-002 + ------- 3V3    |
 All GND (sensors, servo, ESP32) --- GND
                 +-----------------+

 SG90 red ---- +5V of servo supply      (see §3)
 SG90 brown -- GND of servo supply ---- also to Nucleo GND
```

## 3. Things to Check When Wiring

### Safety first
- **Unplug every USB cable before changing wires.**
- Follow the **letters printed on each module**, not the pin order. A module was already plugged in backwards once during testing.
- Check each Dupont wire is tight. Loose wires caused "stuck" knob readings twice in testing.

### Voltage
- **KY-040 and KY-002 use 3V3 only.** Do not connect them to 5V.
- **The SG90 needs 5V.** It does not work properly from 3V3.
- The servo's control signal (orange) can come straight from PB6. A 3.3 V signal is enough for the SG90.

### Servo power (most important)
- The SG90 can draw up to about **650 mA** for a moment when it starts or gets stuck. When the Nucleo is powered from its ST-LINK USB, the whole board is limited to about **300 mA**. A big current spike can **reset the STM32** or drop the USB connection.
- **Recommended:** power the servo from a separate 5V supply (a USB power bank or 5V adapter with a breakout, or a 4×AA battery pack).
- **Always connect the servo supply GND to the Nucleo GND.** Without a common ground, the PWM signal has no reference and the servo will not move or will jitter.
- Put a **470–1000 µF capacitor** across the servo's 5V and GND, close to the servo, to absorb spikes (mind the polarity: `-` to GND).
- For a quick test only, the Nucleo **5V** pin may work with no load on the servo. If the board resets when the servo moves, switch to a separate supply.

### Servo mechanics
- Test the angles **before attaching the latch**. Set `VAULT_SERVO_LOCK_DEG` and `VAULT_SERVO_UNLOCK_DEG` in `vault_config.h`.
- The latch must not block the servo at its end position. A blocked (stalled) servo keeps drawing high current, gets hot and can be damaged.
- If the servo buzzes at 0°, use 5–10° instead.

### Buzzer
- KY-006 is wired directly with **no resistor**. The code keeps it at 10% duty and at most 300 ms per tone. **Do not raise these limits** unless you add a 100–330 Ω resistor in series.

### Tamper sensor
- Mount the KY-002 firmly on the vault body, and **away from the servo**. The servo shakes when it moves. The code ignores tamper for 0.5 s after each servo move, but a sensor touching the servo can still cause false alarms.

### ESP32-S3
- **TX goes to RX, and RX goes to TX** (crossed), as in the table.
- **Do not connect 3V3 or 5V between the Nucleo and the ESP32.** Each board is powered by its own USB cable. Only GND is shared.
- Plug the ESP32 USB cable into the port marked **`COM` / `UART`**, not `USB`.

### Pins you must not use for anything else
| Pin | Reason |
|---|---|
| PA2, PA3 | USART2 → ST-LINK debug console |
| PA5 | LD2 LED |
| PA13, PA14 | SWD programming / debugging |
| PB3 | SWO debug trace |
| PB10 | Was reserved for the KY-019 relay. Now free (relay is not used). |
