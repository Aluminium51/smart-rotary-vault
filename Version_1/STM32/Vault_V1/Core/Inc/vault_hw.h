/* vault_hw.h - Drivers for the vault hardware (knob, tamper, servo, buzzer, LED). */
#ifndef VAULT_HW_H
#define VAULT_HW_H

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
  TONE_TICK,   /* one knob click        */
  TONE_CLICK,  /* number confirmed      */
  TONE_OK,     /* correct code          */
  TONE_ERROR,  /* wrong code / rejected */
  TONE_UNLOCK, /* vault opened: short melody */
  TONE_LOCK    /* vault closed: short melody */
} VaultTone;

void     Hw_Init(void);

int32_t  Hw_EncoderTakeSteps(void);  /* knob clicks since last call, + = clockwise */
bool     Hw_ButtonPressed(void);     /* true once per knob press (debounced, on press-down) */

bool     Hw_TamperTake(void);        /* true once per detected tamper burst */
void     Hw_TamperIsr(void);         /* call from EXTI callback for TAMPER_Pin */
/* Vibration edges counted since the last call; *triggered = a tamper burst
 * was confirmed in that time (the line is then masked, so edges stop counting). */
uint32_t Hw_TamperTakeSample(bool *triggered);

uint32_t Hw_ServoSet(bool locked);   /* returns the pulse width in us */

void    Hw_BuzzerPlay(VaultTone tone);   /* short one-shot sound */
void    Hw_BuzzerSetAlarm(bool on);      /* looping alarm in the background */
void    Hw_BuzzerPoll(void);             /* call every loop */

void    Hw_Led(bool on);

#endif /* VAULT_HW_H */
