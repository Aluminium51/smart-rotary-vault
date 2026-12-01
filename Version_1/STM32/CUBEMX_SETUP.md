# STM32CubeMX Setup — Vault_V1 (Nucleo-F411RE)

Step-by-step clicks to create the `Vault_V1` STM32 project from scratch. Follow it the same way every time so every project has identical settings.

Written for STM32CubeMX 6.x and STM32CubeIDE 2.x (CubeIDE 2.x cannot edit `.ioc` files, so all configuration is done in standalone CubeMX).

> ⚠️ **User Labels must match exactly.** The code uses `ENC_SW`, `TAMPER`, `LD2` and `ESP_RX`. A different spelling causes build errors.

---

## Summary (for quick checks)

| Pin | Function | User Label | Device | Settings |
|---|---|---|---|---|
| PA0 | TIM2_CH1 | ENC_CLK | KY-040 CLK | Encoder, Pull-up, filter 15 |
| PA1 | TIM2_CH2 | ENC_DT | KY-040 DT | Encoder, Pull-up, filter 15 |
| PB5 | GPIO_EXTI5 | **ENC_SW** | KY-040 SW | Falling edge, Pull-up |
| PA8 | GPIO_EXTI8 | **TAMPER** | KY-002 S | Rising/Falling edge, Pull-up |
| PB4 | TIM3_CH1 | BUZZER | KY-006 S | PWM, PSC 83, ARR 999 |
| PB6 | TIM4_CH1 | SERVO | SG90 signal | PWM, PSC 83, ARR 19999 |
| PA9 | USART1_TX | ESP_TX | ESP32 GPIO18 | 115200 8N1 |
| PA10 | USART1_RX | **ESP_RX** | ESP32 GPIO17 | 115200 8N1, interrupt on |
| PA2 / PA3 | USART2 | (board default) | ST-LINK COM3 | 115200 8N1 |
| PA5 | GPIO_Output | **LD2** | Green LED | board default |

| Interrupt | Enabled |
|---|---|
| EXTI line[9:5] | ✅ (PB5, PA8) |
| USART1 global | ✅ |

| Clock | Value |
|---|---|
| Source | HSI → PLL (/M 16, ×N 336, /P 4) |
| SYSCLK / HCLK | 84 MHz |
| APB1 / APB1 timers | 42 MHz / 84 MHz |
| APB2 / APB2 timers | 84 MHz / 84 MHz |

---

## Part 0 — Know the screen

After the project opens you are on the **Pinout & Configuration** tab:

```text
┌───────────────┬──────────────────────────┬─────────────────────┐
│ Categories    │ Mode (top)               │  Pinout view        │
│  System Core  │                          │  (picture of chip)  │
│  Analog       │ Configuration (bottom)   │                     │
│  Timers       │  Parameter Settings |    │                     │
│  Connectivity │  NVIC | GPIO Settings    │  🔍 search box      │
│  ...          │                          │     (bottom)        │
└───────────────┴──────────────────────────┴─────────────────────┘
```

- **Find a pin:** type its name (for example `PA0`) in the 🔍 search box under the chip picture. The pin blinks.
- **Pin colors:**
  - 🟢 **green** = OK
  - 🟠 **orange/yellow** = pin assigned, but its peripheral is not set up yet (normal for a moment)
  - 🔴 **red** = conflict, stop and check
- **Zoom** with the mouse wheel.
- **Left-click** a pin to choose its function. **Right-click** a pin → **Enter User Label** to name it.

---

## Part 1 — New project

1. Open **STM32CubeMX**.
2. Menu `File` → `New Project…` (wait if it downloads data).
3. Click the **Board Selector** tab at the top of the window.
4. In the **Commercial Part Number** box on the left, type `NUCLEO-F411RE`.
5. In the **Boards List** at the bottom, click the **NUCLEO-F411RE** row.
6. Click **Start Project** (top right).
7. Popup "Initialize all peripherals with their default Mode?" → **Yes**.

✅ **Expected:** a chip picture with some pins already green (PA2, PA3, PA5, PC13, PA13, PA14).

---

## Part 2 — KY-040 rotary encoder

### 2.1 Pins
1. Search `PA0` → **left-click** PA0 → choose **`TIM2_CH1`**.
2. **Right-click** PA0 → **Enter User Label** → type `ENC_CLK` → Enter.
3. Search `PA1` → left-click → **`TIM2_CH2`**. Right-click → Enter User Label → `ENC_DT`.

PA0 and PA1 are orange for now. That is OK.

### 2.2 TIM2 mode
4. Left side: `Categories` → **Timers** → click **TIM2**.
5. **Mode** panel → **Combined Channels** → choose **`Encoder Mode`**.

✅ PA0 and PA1 turn green.

### 2.3 TIM2 parameters
6. **Configuration** panel → **Parameter Settings** tab:

| Section | Field | Set to |
|---|---|---|
| Counter Settings | Prescaler | `0` |
| | Counter Mode | Up |
| | **Counter Period** | **`65535`** ⚠️ default is 4294967295, must change |
| | auto-reload preload | Disable |
| Encoder | Encoder Mode | **Encoder Mode TI1 and TI2** |
| Parameters for Channel 1 | Polarity | Rising Edge |
| | IC Selection | Direct |
| | Prescaler Division Ratio | No division |
| | Input Filter | **`15`** |
| Parameters for Channel 2 | Polarity | Rising Edge |
| | IC Selection | Direct |
| | Prescaler Division Ratio | No division |
| | Input Filter | **`15`** |

### 2.4 Pull-ups
7. TIM2 Configuration panel → **GPIO Settings** tab.
8. Click the **PA0** row → at the bottom, **GPIO Pull-up/Pull-down** → **`Pull-up`**.
9. Click the **PA1** row → **`Pull-up`**.

### 2.5 Knob button
10. Search `PB5` → left-click → **`GPIO_EXTI5`**.
11. Right-click PB5 → Enter User Label → **`ENC_SW`**.

---

## Part 3 — KY-002 tamper sensor

1. Search `PA8` → left-click → **`GPIO_EXTI8`**.
2. Right-click PA8 → Enter User Label → **`TAMPER`**.

---

## Part 4 — Interrupt settings for PB5 and PA8

1. `Categories` → **System Core** → **GPIO**.
2. Configuration panel → **GPIO** tab → click the **PB5** row and set the fields at the bottom:

| Field | Set to |
|---|---|
| GPIO mode | **External Interrupt Mode with Falling edge trigger detection** |
| GPIO Pull-up/Pull-down | **Pull-up** |

3. Click the **PA8** row:

| Field | Set to |
|---|---|
| GPIO mode | **External Interrupt Mode with Rising/Falling edge trigger detection** |
| GPIO Pull-up/Pull-down | **Pull-up** |

4. Same GPIO configuration → **NVIC** tab → tick **Enabled** for **EXTI line[9:5] interrupts**.

---

## Part 5 — KY-006 buzzer

1. Search `PB4` → left-click → **`TIM3_CH1`**. Right-click → Enter User Label → **`BUZZER`**.
2. `Categories` → **Timers** → **TIM3**.
3. **Mode** panel: **Clock Source** → `Internal Clock`. **Channel1** → `PWM Generation CH1`.
4. Configuration → **Parameter Settings**:

| Section | Field | Set to |
|---|---|---|
| Counter Settings | Prescaler | **`83`** |
| | Counter Mode | Up |
| | Counter Period | **`999`** |
| | Internal Clock Division | No Division |
| | auto-reload preload | **Enable** |
| PWM Generation Channel 1 | Mode | PWM mode 1 |
| | Pulse | **`0`** |
| | Output compare preload | Enable |
| | Fast Mode | Disable |
| | CH Polarity | High |

---

## Part 6 — SG90 servo

1. Search `PB6` → left-click → **`TIM4_CH1`**. Right-click → Enter User Label → **`SERVO`**.
2. `Categories` → **Timers** → **TIM4**.
3. **Mode** panel: **Clock Source** → `Internal Clock`. **Channel1** → `PWM Generation CH1`.
4. Configuration → **Parameter Settings**:

| Section | Field | Set to |
|---|---|---|
| Counter Settings | Prescaler | **`83`** |
| | Counter Mode | Up |
| | Counter Period | **`19999`** |
| | Internal Clock Division | No Division |
| | auto-reload preload | **Enable** |
| PWM Generation Channel 1 | Mode | PWM mode 1 |
| | Pulse | **`500`** |
| | Output compare preload | Enable |
| | Fast Mode | Disable |
| | CH Polarity | High |

---

## Part 7 — ESP32 UART (USART1)

1. Search `PA9` → left-click → **`USART1_TX`**. Right-click → Enter User Label → **`ESP_TX`**.
2. Search `PA10` → left-click → **`USART1_RX`**. Right-click → Enter User Label → **`ESP_RX`**.

   Click these two pins **yourself, before** turning on USART1. Otherwise CubeMX may choose PB6/PB7, and PB6 is the servo pin.

3. `Categories` → **Connectivity** → **USART1**.
4. **Mode** panel: **Mode** → `Asynchronous`. **Hardware Flow Control (RS232)** → `Disable`.
5. Configuration → **Parameter Settings**:

| Field | Set to |
|---|---|
| Baud Rate | **115200** Bits/s |
| Word Length | 8 Bits (including Parity) |
| Parity | None |
| Stop Bits | 1 |
| Data Direction | Receive and Transmit |
| Over Sampling | 16 Samples |

6. Configuration → **NVIC Settings** tab → tick **Enabled** for **USART1 global interrupt**. ⚠️ Required.

✅ **Check:** PB6 is still **TIM4_CH1 (SERVO)**, and PA9/PA10 are green.

---

## Part 8 — Check the board defaults (look only, no changes)

| Where | Should be |
|---|---|
| Connectivity → USART2 | Mode Asynchronous, Baud Rate 115200, pins PA2/PA3 |
| Pin PA5 | GPIO_Output, label **LD2** (or "LD2 [Green Led]", both are fine) |
| System Core → SYS | Debug = Serial Wire, Timebase Source = SysTick |

---

## Part 9 — Clock (84 MHz)

1. Click the **Clock Configuration** tab at the top.
2. If a popup offers to run the automatic clock solver, click **No**.
3. Set these boxes in the diagram:

| Box in the diagram | Set to |
|---|---|
| **PLL Source Mux** (radio buttons) | **HSI** |
| **/M** dropdown | **/16** |
| **\*N** dropdown | **X 336** |
| **/P** dropdown | **/4** |
| **System Clock Mux** (radio buttons) | **PLLCLK** |
| AHB Prescaler | /1 |
| **APB1 Prescaler** | **/2** |
| APB2 Prescaler | /1 |

✅ **Expected:** **HCLK = 84 MHz**, **APB1 Timer clocks = 84 MHz**, no red boxes. The timer prescaler `83` depends on this 84 MHz timer clock (84 MHz / 84 = 1 MHz tick).

---

## Part 10 — Project settings

1. Click the **Project Manager** tab at the top.
2. Left side **Project**:

| Field | Set to |
|---|---|
| Project Name | **`Vault_V1`** |
| Project Location | **Browse** → `C:\Year3-1\Embedded\Project\smart-rotary-vault\Version_1\STM32` |
| Toolchain / IDE | **STM32CubeIDE** |
| Generate Under Root | ✅ ticked |

3. Left side **Code Generator**: leave the defaults. Do **not** tick "Generate peripheral initialization as a pair of '.c/.h' files per peripheral".

---

## Part 11 — Save and generate

1. Press **Ctrl+S**.
2. Click **GENERATE CODE** (top right).
3. If it asks to download a firmware package → **Yes** and wait.
4. Popup "Code Generation" → **Close**.

✅ **Expected:** `Version_1\STM32\Vault_V1\` now contains `Core\`, `Drivers\` and `Vault_V1.ioc`.

---

## Part 12 — Import into STM32CubeIDE (first time only)

1. `File` → `Import…` → **General** → **Existing Projects into Workspace** → **Next**.
2. **Select root directory** → **Browse** → `C:\Year3-1\Embedded\Project\smart-rotary-vault\Version_1\STM32\Vault_V1` → **Finish**.

✅ **Expected:** `Vault_V1` appears in **Project Explorer**.

---

## Changing the configuration later

1. Open `Vault_V1.ioc` in **STM32CubeMX** (`File → Load Project`).
2. Change only what you need → `Ctrl+S` → **GENERATE CODE**.
3. In CubeIDE: right-click `Vault_V1` → **Refresh** (F5) → Build.

Code inside `/* USER CODE BEGIN … */ … /* USER CODE END … */` and the `vault_*.c / vault_*.h` files are kept when you regenerate. Anything written outside the USER CODE blocks in generated files is **lost**.

---

## Final checklist

- [ ] Board: NUCLEO-F411RE, default peripherals = Yes
- [ ] PA0 `TIM2_CH1` ENC_CLK, PA1 `TIM2_CH2` ENC_DT, both Pull-up
- [ ] TIM2 Encoder Mode TI1 and TI2, Period **65535**, filters 15
- [ ] PB5 `GPIO_EXTI5` **ENC_SW**, Falling, Pull-up
- [ ] PA8 `GPIO_EXTI8` **TAMPER**, Rising/Falling, Pull-up
- [ ] EXTI line[9:5] interrupt enabled
- [ ] PB4 `TIM3_CH1` BUZZER, PSC 83, Period 999, Pulse 0, preload Enable
- [ ] PB6 `TIM4_CH1` SERVO, PSC 83, Period 19999, Pulse 500, preload Enable
- [ ] PA9 `USART1_TX` ESP_TX, PA10 `USART1_RX` **ESP_RX**, 115200
- [ ] USART1 global interrupt enabled
- [ ] USART2 115200 (default), PA5 **LD2** (default)
- [ ] Clock: HSI, /16, ×336, /4 → 84 MHz, APB1 /2, APB2 /1
- [ ] Project Name `Vault_V1`, location `Version_1\STM32`, toolchain STM32CubeIDE
- [ ] No 🟠 or 🔴 pins left
- [ ] Code generated, project imported into CubeIDE
