/* vault_link.h - UART line protocol STM32 <-> ESP32-S3 (see Version_1/UART_PROTOCOL.md). */
#ifndef VAULT_LINK_H
#define VAULT_LINK_H

#include <stdbool.h>
#include <stdint.h>

#define LINK_CMD_ID_MAX 24U

typedef enum
{
  CMD_LOCKOUT,
  CMD_SILENCE,
  CMD_SET_CODE   /* $CMD,<id>,CODE,<current a-b-c>,<new a-b-c> */
} LinkCommandKind;

typedef struct
{
  char id[LINK_CMD_ID_MAX + 1U];
  LinkCommandKind kind;
  uint8_t current_code[3];  /* CMD_SET_CODE only. Wipe after use. */
  uint8_t new_code[3];      /* CMD_SET_CODE only. Wipe after use. */
} LinkCommand;

typedef struct
{
  const char *state;
  uint8_t failed;
  bool alarm;
  bool silenced;
  uint8_t entry_count;
  uint32_t remaining_s;
} LinkStatus;

void Link_Init(void);
bool Link_Poll(LinkCommand *out);   /* true when a valid command arrived */

void Link_SendStatus(const LinkStatus *status);
void Link_SendEvent(const char *name);
void Link_SendDial(int32_t position, int8_t direction);  /* direction +1 CW, -1 CCW, 0 IDLE */
/* VB,<threshold>,<window_ms>,<period_ms>,<s1>..<sN> */
void Link_SendVibration(uint32_t threshold, uint32_t window_ms, uint32_t period_ms,
                        const uint8_t *samples, uint32_t count);
void Link_SendAck(const char *id, bool executed, const char *reason);

void Link_RxIsr(void);     /* call from HAL_UART_RxCpltCallback (USART1) */
void Link_ErrorIsr(void);  /* call from HAL_UART_ErrorCallback  (USART1) */

#endif /* VAULT_LINK_H */
