/* vault_hw.c - Drivers for the vault hardware.
 * Encoder, switch, tamper and buzzer logic is taken from the passed tests in
 * DeviceTesting/STM32_Test_file/Test1 and made non-blocking. */
#include "vault_hw.h"

#include "main.h"
#include "vault_config.h"

extern TIM_HandleTypeDef htim2;  /* KY-040 encoder  */
extern TIM_HandleTypeDef htim3;  /* KY-006 buzzer   */
extern TIM_HandleTypeDef htim4;  /* SG90 servo      */

/* ======================================================================= */
/* KY-040 encoder                                                          */
/* ======================================================================= */
static uint16_t enc_last_cnt;
static int32_t  enc_raw_total;
static int32_t  enc_anchor;

/* Hysteresis: one step only after a full detent of travel from the last step,
 * so half-click rocking never counts. Uses TIM2 counts only (raw GPIO reads
 * run ahead of the filtered timer and must not drive the anchor). */
int32_t Hw_EncoderTakeSteps(void)
{
  uint16_t cnt = (uint16_t)__HAL_TIM_GET_COUNTER(&htim2);
  enc_raw_total += (int16_t)(uint16_t)(cnt - enc_last_cnt);  /* 16-bit wrap-safe */
  enc_last_cnt = cnt;

  int32_t steps = 0;
  while ((enc_raw_total - enc_anchor) >= VAULT_ENC_COUNTS_PER_DETENT)
  {
    enc_anchor += VAULT_ENC_COUNTS_PER_DETENT;
    steps++;
  }
  while ((enc_raw_total - enc_anchor) <= -VAULT_ENC_COUNTS_PER_DETENT)
  {
    enc_anchor -= VAULT_ENC_COUNTS_PER_DETENT;
    steps--;
  }
  return steps;
}

/* ======================================================================= */
/* KY-040 push switch (active-low, polled + debounced)                     */
/* Fires once when the button goes down, however long it is held.          */
/* ======================================================================= */
bool Hw_ButtonPressed(void)
{
  static GPIO_PinState stable = GPIO_PIN_SET;
  static GPIO_PinState candidate = GPIO_PIN_SET;
  static uint32_t change_tick;

  uint32_t now = HAL_GetTick();
  GPIO_PinState pin = HAL_GPIO_ReadPin(ENC_SW_GPIO_Port, ENC_SW_Pin);

  if (pin != candidate)
  {
    candidate = pin;
    change_tick = now;
    return false;
  }
  if ((candidate != stable) && ((now - change_tick) >= VAULT_SW_DEBOUNCE_MS))
  {
    stable = candidate;
    return stable == GPIO_PIN_RESET;
  }
  return false;
}

/* ======================================================================= */
/* KY-002 tamper                                                           */
/* A shake gives bursts of up to ~1000 edges / 10 ms, so the ISR masks     */
/* EXTI8 as soon as a burst is confirmed and the main loop re-arms it.     */
/* ======================================================================= */
static volatile uint32_t tamper_win_start;
static volatile uint32_t tamper_win_edges;
static volatile uint32_t tamper_masked_at;
static volatile bool     tamper_masked;
static volatile bool     tamper_flag;
/* For the web vibration graph: edges and detections per sample period. */
static volatile uint32_t tamper_sample_edges;
static volatile bool     tamper_sample_trigger;

void Hw_TamperIsr(void)
{
  uint32_t now = HAL_GetTick();
  tamper_sample_edges++;
  if ((now - tamper_win_start) > VAULT_TAMPER_WINDOW_MS)
  {
    tamper_win_start = now;
    tamper_win_edges = 0U;
  }
  tamper_win_edges++;
  if (tamper_win_edges >= VAULT_TAMPER_MIN_EDGES)
  {
    tamper_flag = true;
    tamper_sample_trigger = true;
    EXTI->IMR &= ~TAMPER_Pin;          /* EXTI line n == pin n */
    tamper_masked = true;
    tamper_masked_at = now;
  }
}

bool Hw_TamperTake(void)
{
  /* The ISR cannot run while the line is masked, so no race here. */
  if (tamper_masked && ((HAL_GetTick() - tamper_masked_at) >= VAULT_TAMPER_REARM_MS))
  {
    tamper_masked = false;
    tamper_win_edges = 0U;
    __HAL_GPIO_EXTI_CLEAR_IT(TAMPER_Pin);
    EXTI->IMR |= TAMPER_Pin;
  }

  if (!tamper_flag)
  {
    return false;
  }
  __disable_irq();
  tamper_flag = false;
  __enable_irq();
  return true;
}

uint32_t Hw_TamperTakeSample(bool *triggered)
{
  __disable_irq();
  uint32_t edges = tamper_sample_edges;
  bool trig = tamper_sample_trigger;
  tamper_sample_edges = 0U;
  tamper_sample_trigger = false;
  __enable_irq();
  *triggered = trig;
  return edges;
}

/* ======================================================================= */
/* SG90 servo: TIM4_CH1 on PB6, 1 MHz tick, ARR 19999 -> 50 Hz             */
/* ======================================================================= */
static uint32_t servo_pulse_us(uint32_t deg)
{
  if (deg > 180U)
  {
    deg = 180U;
  }
  return VAULT_SERVO_MIN_US + ((deg * (VAULT_SERVO_MAX_US - VAULT_SERVO_MIN_US)) / 180U);
}

uint32_t Hw_ServoSet(bool locked)
{
  uint32_t deg = locked ? VAULT_SERVO_LOCK_DEG : VAULT_SERVO_UNLOCK_DEG;
  uint32_t pulse = servo_pulse_us(deg);
  __HAL_TIM_SET_COMPARE(&htim4, TIM_CHANNEL_1, pulse);
  return pulse;
}

/* ======================================================================= */
/* KY-006 buzzer: non-blocking pattern player                              */
/* No series resistor -> 10% duty and every tone <= 300 ms.                */
/* ======================================================================= */
typedef struct
{
  uint16_t hz;  /* 0 = silence */
  uint16_t ms;
} ToneStep;

static const ToneStep k_tick[]  = { { VAULT_TONE_TICK_HZ, 8U } };
static const ToneStep k_click[] = { { VAULT_TONE_CLICK_HZ, 30U } };
static const ToneStep k_ok[]    = { { VAULT_TONE_OK_HZ, 80U }, { 0U, 80U }, { VAULT_TONE_OK_HZ, 80U } };
static const ToneStep k_error[] = { { VAULT_TONE_ERROR_HZ, 300U } };

/* "Vault opened" melody (~1.2 s): rising C-major arpeggio C5 E5 G5 C6,
 * then a short G5 -> C6 ending. Every note <= 300 ms (buzzer limit). */
#define NOTE_C5  523U
#define NOTE_E5  659U
#define NOTE_G5  784U
#define NOTE_C6  1047U
static const ToneStep k_unlock[] = {
  { NOTE_C5, 120U }, { 0U, 30U },
  { NOTE_E5, 120U }, { 0U, 30U },
  { NOTE_G5, 120U }, { 0U, 30U },
  { NOTE_C6, 250U }, { 0U, 80U },
  { NOTE_G5, 120U }, { 0U, 30U },
  { NOTE_C6, 300U }
};

/* "Vault closed" melody (~0.9 s): the opening arpeggio falling C6 G5 E5 C5,
 * with a low final note. */
static const ToneStep k_lock[] = {
  { NOTE_C6, 110U }, { 0U, 30U },
  { NOTE_G5, 110U }, { 0U, 30U },
  { NOTE_E5, 110U }, { 0U, 30U },
  { NOTE_C5, 300U }
};
/* Aggressive siren (~0.65 s cycle): 6-step rising sweep, rapid warble,
 * then a short gap. The gap keeps the average drive on the resistor-less
 * buzzer pin close to the tested limits. */
#define ALARM_SWEEP(k) ((uint16_t)(VAULT_TONE_ALARM_LOW_HZ + \
  (((VAULT_TONE_ALARM_HIGH_HZ - VAULT_TONE_ALARM_LOW_HZ) * (k)) / 5U)))
static const ToneStep k_alarm[] = {
  { ALARM_SWEEP(0U), 40U }, { ALARM_SWEEP(1U), 40U }, { ALARM_SWEEP(2U), 40U },
  { ALARM_SWEEP(3U), 40U }, { ALARM_SWEEP(4U), 40U }, { ALARM_SWEEP(5U), 40U },
  { VAULT_TONE_ALARM_HIGH_HZ, 70U }, { VAULT_TONE_ALARM_LOW_HZ, 70U },
  { VAULT_TONE_ALARM_HIGH_HZ, 70U }, { VAULT_TONE_ALARM_LOW_HZ, 70U },
  { 0U, 120U }
};

#define COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))

static const ToneStep *fg_seq;     /* one-shot sound, has priority */
static uint32_t fg_len;
static uint32_t fg_idx;
static bool     alarm_on;
static bool     alarm_running;
static uint32_t alarm_idx;
static uint32_t step_tick;

static void tone_apply(uint16_t hz)
{
  if (hz == 0U)
  {
    __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_1, 0U);
  }
  else
  {
    uint32_t period = VAULT_BUZZER_TICK_HZ / hz;
    __HAL_TIM_SET_AUTORELOAD(&htim3, period - 1U);
    __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_1, (period * VAULT_BUZZER_DUTY_PERCENT) / 100U);
  }
  /* Load preloaded ARR/CCR now instead of at the next update event. */
  HAL_TIM_GenerateEvent(&htim3, TIM_EVENTSOURCE_UPDATE);
}

static uint32_t step_ms(const ToneStep *s)
{
  if ((s->hz != 0U) && (s->ms > VAULT_BUZZER_MAX_BEEP_MS))
  {
    return VAULT_BUZZER_MAX_BEEP_MS;
  }
  return s->ms;
}

void Hw_BuzzerPlay(VaultTone tone)
{
  switch (tone)
  {
    case TONE_TICK:  fg_seq = k_tick;  fg_len = COUNT_OF(k_tick);  break;
    case TONE_CLICK: fg_seq = k_click; fg_len = COUNT_OF(k_click); break;
    case TONE_OK:    fg_seq = k_ok;    fg_len = COUNT_OF(k_ok);    break;
    case TONE_UNLOCK: fg_seq = k_unlock; fg_len = COUNT_OF(k_unlock); break;
    case TONE_LOCK:  fg_seq = k_lock;  fg_len = COUNT_OF(k_lock);  break;
    default:         fg_seq = k_error; fg_len = COUNT_OF(k_error); break;
  }
  fg_idx = 0U;
  alarm_running = false;  /* alarm restarts after the one-shot ends */
  step_tick = HAL_GetTick();
  tone_apply(fg_seq[0].hz);
}

void Hw_BuzzerSetAlarm(bool on)
{
  alarm_on = on;
}

void Hw_BuzzerPoll(void)
{
  uint32_t now = HAL_GetTick();

  if (fg_seq != NULL)
  {
    if ((now - step_tick) >= step_ms(&fg_seq[fg_idx]))
    {
      fg_idx++;
      step_tick = now;
      if (fg_idx >= fg_len)
      {
        fg_seq = NULL;
        tone_apply(0U);
      }
      else
      {
        tone_apply(fg_seq[fg_idx].hz);
      }
    }
    return;
  }

  if (alarm_on)
  {
    if (!alarm_running)
    {
      alarm_running = true;
      alarm_idx = 0U;
      step_tick = now;
      tone_apply(k_alarm[0].hz);
    }
    else if ((now - step_tick) >= step_ms(&k_alarm[alarm_idx]))
    {
      alarm_idx = (alarm_idx + 1U) % COUNT_OF(k_alarm);
      step_tick = now;
      tone_apply(k_alarm[alarm_idx].hz);
    }
  }
  else if (alarm_running)
  {
    alarm_running = false;
    tone_apply(0U);
  }
}

/* ======================================================================= */
/* LD2 + init                                                              */
/* ======================================================================= */
void Hw_Led(bool on)
{
  HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

void Hw_Init(void)
{
  if (HAL_TIM_Encoder_Start(&htim2, TIM_CHANNEL_ALL) != HAL_OK)
  {
    Error_Handler();
  }
  enc_last_cnt = (uint16_t)__HAL_TIM_GET_COUNTER(&htim2);

  __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_1, 0U);  /* buzzer silent */
  if (HAL_TIM_PWM_Start(&htim3, TIM_CHANNEL_1) != HAL_OK)
  {
    Error_Handler();
  }

  (void)Hw_ServoSet(true);                            /* fail-safe: locked */
  if (HAL_TIM_PWM_Start(&htim4, TIM_CHANNEL_1) != HAL_OK)
  {
    Error_Handler();
  }
}
