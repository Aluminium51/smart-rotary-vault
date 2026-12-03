/* vault_config.h - All tunable settings for the Smart Rotary Vault (Version 1).
 * Values follow Plan/STATE_MACHINE.md. Change them here only. */
#ifndef VAULT_CONFIG_H
#define VAULT_CONFIG_H

/* ---- Combination --------------------------------------------------------
 * 3 numbers, each 0..99. Each number is counted in knob clicks from 0
 * (clockwise = +1, counter-clockwise = -1, wraps 0 <-> 99).
 * CHANGE THIS BEFORE THE DEMO. It never leaves the STM32. */
#define VAULT_CODE_LEN              3U
#define VAULT_CODE                  { 12U, 5U, 30U }
#define VAULT_DIAL_SIZE             100

/* ---- Authentication ---------------------------------------------------- */
#define VAULT_MAX_ATTEMPTS          3U
#define VAULT_ENTRY_TIMEOUT_MS      10000U   /* idle time before a partial entry is dropped */
#define VAULT_LOCKOUT_MS            60000U   /* after 3 wrong codes */
#define VAULT_REMOTE_LOCKOUT_MS     300000U  /* admin LOCKOUT command (5 min) */
#define VAULT_ALARM_BLOCK_MS        60000U   /* knob blocked after 3 wrong codes during ALARM */
#define VAULT_AUTO_RELOCK_MS        0U       /* 0 = OFF: locks only on a knob press (or remote lockout). e.g. 15000U = auto-lock after 15 s */

/* ---- KY-040 rotary encoder + switch ------------------------------------ */
#define VAULT_ENC_COUNTS_PER_DETENT 4        /* measured in DeviceTesting */
#define VAULT_SW_DEBOUNCE_MS        20U

/* ---- KY-002 tamper ----------------------------------------------------- */
#define VAULT_TAMPER_MIN_EDGES      3U       /* edges needed ...            */
#define VAULT_TAMPER_WINDOW_MS      500U     /* ... inside this window      */
#define VAULT_TAMPER_REARM_MS       200U     /* EXTI8 masked after a burst  */
#define VAULT_SERVO_TAMPER_MASK_MS  700U     /* ignore tamper after servo moves (180 deg takes ~0.4 s) */

/* ---- SG90 servo (TIM4_CH1, 1 MHz tick, 20 ms period) -------------------
 * Tune the two angles on the real latch. If the servo buzzes at 0 deg,
 * use 5-10 deg instead. */
#define VAULT_SERVO_LOCK_DEG        0U
#define VAULT_SERVO_UNLOCK_DEG      90U      /* 90 deg swing from LOCK */
#define VAULT_SERVO_MIN_US          500U     /* pulse for 0 deg   */
#define VAULT_SERVO_MAX_US          2500U    /* pulse for 180 deg */

/* ---- KY-006 buzzer (no series resistor: keep these limits) ------------- */
#define VAULT_BUZZER_TICK_HZ        1000000U /* TIM3 PSC=83 */
#define VAULT_BUZZER_DUTY_PERCENT   10U
#define VAULT_BUZZER_MAX_BEEP_MS    300U

/* Tone pitch in Hz (lower = deeper sound). Allowed range 100..10000. */
#define VAULT_TONE_TICK_HZ          1500U   /* each knob click     */
#define VAULT_TONE_CLICK_HZ         1200U   /* number confirmed    */
#define VAULT_TONE_OK_HZ            1200U   /* correct code        */
#define VAULT_TONE_ERROR_HZ         300U    /* wrong code          */
/* Alarm: fast rising sweep LOW -> HIGH, then a rapid HIGH/LOW warble.
 * The KY-006 is loudest around 2-3 kHz. */
#define VAULT_TONE_ALARM_LOW_HZ     1500U   /* siren, low end      */
#define VAULT_TONE_ALARM_HIGH_HZ    3000U   /* siren, high end     */

/* ---- Reporting --------------------------------------------------------- */
#define VAULT_STATUS_HEARTBEAT_MS   5000U

/* Live dial ($DL) to the ESP32 / web. Owner decision 2026-12-01: the dial
 * number is shown on the web in real time. NOTE: anyone who can see the
 * dashboard or the database can then read the code while it is entered. */
#define VAULT_DIAL_REPORT_MS        100U    /* at most 10 dial reports per second */
#define VAULT_DIAL_IDLE_MS          600U    /* knob still this long -> direction IDLE */

/* Vibration graph ($VB): KY-002 pulses counted per sample, sent once per
 * batch. A sample with a confirmed tamper burst reports at least
 * VAULT_TAMPER_MIN_EDGES (pulses stop being counted while EXTI is masked). */
#define VAULT_VIB_SAMPLE_MS         250U
#define VAULT_VIB_SAMPLES           4U      /* 4 x 250 ms = one $VB line per second */

/* 1 = print the dial number on the USB debug console (USART2 / COM3) so you
 * can learn the knob. This is local only, never sent to the ESP32.
 * Set to 0 for the final demo. */
#define VAULT_DEBUG_DIAL            1

#endif /* VAULT_CONFIG_H */
