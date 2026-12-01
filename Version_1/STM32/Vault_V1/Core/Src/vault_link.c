/* vault_link.c - UART line protocol STM32 <-> ESP32-S3.
 * Frame: "$<payload>*<XOR checksum, 2 hex>\n". USART1 115200 8N1.
 * RX uses a 1-byte interrupt into a ring buffer (needs USART1 global
 * interrupt enabled in CubeMX). TX is blocking (< 6 ms per line). */
#include "vault_link.h"

#include <stdio.h>
#include <string.h>

#include "main.h"

extern UART_HandleTypeDef huart1;

#define RX_RING_SIZE  256U
#define LINE_MAX      80U

static volatile uint8_t  rx_ring[RX_RING_SIZE];
static volatile uint32_t rx_head;
static volatile uint32_t rx_tail;
static volatile uint32_t rx_dropped;
static uint8_t rx_byte;

static char     line_buf[LINE_MAX + 1U];
static uint32_t line_len;
static bool     line_overflow;

/* ---------------- ISR side ---------------- */
static void rx_arm(void)
{
  (void)HAL_UART_Receive_IT(&huart1, &rx_byte, 1U);
}

void Link_RxIsr(void)
{
  uint32_t next = (rx_head + 1U) % RX_RING_SIZE;
  if (next != rx_tail)
  {
    rx_ring[rx_head] = rx_byte;
    rx_head = next;
  }
  else
  {
    rx_dropped++;
  }
  rx_arm();
}

void Link_ErrorIsr(void)
{
  __HAL_UART_CLEAR_OREFLAG(&huart1);
  rx_arm();
}

void Link_Init(void)
{
  /* Pull-up on PA10 (USART1 RX) so the line stays idle-high and reads no
   * noise when the ESP32 is not connected. Harmless when it is connected. */
  GPIO_InitTypeDef gpio = { 0 };
  gpio.Pin = ESP_RX_Pin;
  gpio.Mode = GPIO_MODE_AF_PP;
  gpio.Pull = GPIO_PULLUP;
  gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  gpio.Alternate = GPIO_AF7_USART1;
  HAL_GPIO_Init(ESP_RX_GPIO_Port, &gpio);

  rx_arm();
}

/* ---------------- TX ---------------- */
static uint8_t checksum(const char *s, size_t len)
{
  uint8_t cs = 0U;
  for (size_t i = 0U; i < len; i++)
  {
    cs ^= (uint8_t)s[i];
  }
  return cs;
}

static void send_payload(const char *payload)
{
  char line[LINE_MAX + 8U];
  int len = snprintf(line, sizeof(line), "$%s*%02X\n", payload,
                     checksum(payload, strlen(payload)));
  if ((len > 0) && ((size_t)len < sizeof(line)))
  {
    (void)HAL_UART_Transmit(&huart1, (uint8_t *)line, (uint16_t)len, 20U);
  }
}

void Link_SendStatus(const LinkStatus *s)
{
  char payload[LINE_MAX];
  (void)snprintf(payload, sizeof(payload), "ST,%s,%u,%u,%u,%u,%lu",
                 s->state, s->failed, s->alarm ? 1U : 0U, s->silenced ? 1U : 0U,
                 s->entry_count, s->remaining_s);
  send_payload(payload);
}

void Link_SendDial(int32_t position, int8_t direction)
{
  char payload[LINE_MAX];
  (void)snprintf(payload, sizeof(payload), "DL,%ld,%s", position,
                 (direction > 0) ? "CW" : (direction < 0) ? "CCW" : "IDLE");
  send_payload(payload);
}

void Link_SendVibration(uint32_t threshold, uint32_t window_ms, uint32_t period_ms,
                        const uint8_t *samples, uint32_t count)
{
  char payload[LINE_MAX];
  int len = snprintf(payload, sizeof(payload), "VB,%lu,%lu,%lu", threshold, window_ms, period_ms);
  for (uint32_t i = 0U; (i < count) && (len > 0) && ((size_t)len < sizeof(payload)); i++)
  {
    len += snprintf(&payload[len], sizeof(payload) - (size_t)len, ",%u", samples[i]);
  }
  if ((len > 0) && ((size_t)len < sizeof(payload)))
  {
    send_payload(payload);
  }
}

void Link_SendEvent(const char *name)
{
  char payload[LINE_MAX];
  (void)snprintf(payload, sizeof(payload), "EV,%s", name);
  send_payload(payload);
}

void Link_SendAck(const char *id, bool executed, const char *reason)
{
  char payload[LINE_MAX];
  (void)snprintf(payload, sizeof(payload), "ACK,%s,%s,%s",
                 id, executed ? "EXECUTED" : "REJECTED", reason);
  send_payload(payload);
  printf("[LINK] ack %s %s %s\r\n", id, executed ? "EXECUTED" : "REJECTED", reason);
}

/* ---------------- RX parsing ---------------- */
static int hex_val(char c)
{
  if ((c >= '0') && (c <= '9')) return c - '0';
  if ((c >= 'A') && (c <= 'F')) return c - 'A' + 10;
  if ((c >= 'a') && (c <= 'f')) return c - 'a' + 10;
  return -1;
}

static bool id_valid(const char *id)
{
  size_t len = strlen(id);
  if ((len == 0U) || (len > LINK_CMD_ID_MAX))
  {
    return false;
  }
  for (size_t i = 0U; i < len; i++)
  {
    char c = id[i];
    bool ok = ((c >= '0') && (c <= '9')) || ((c >= 'A') && (c <= 'Z')) ||
              ((c >= 'a') && (c <= 'z')) || (c == '-') || (c == '_');
    if (!ok)
    {
      return false;
    }
  }
  return true;
}

/* "a-b-c" with each number 0..99 -> out[3]. */
static bool parse_code(const char *s, uint8_t out[3])
{
  for (uint32_t i = 0U; i < 3U; i++)
  {
    uint32_t value = 0U;
    uint32_t digits = 0U;
    while ((*s >= '0') && (*s <= '9') && (digits < 2U))
    {
      value = (value * 10U) + (uint32_t)(*s - '0');
      s++;
      digits++;
    }
    if (digits == 0U)
    {
      return false;
    }
    out[i] = (uint8_t)value;
    if (i < 2U)
    {
      if (*s != '-')
      {
        return false;
      }
      s++;
    }
  }
  return *s == '\0';
}

/* Validates "$CMD,<id>,<LOCKOUT|SILENCE>*CS" or
 * "$CMD,<id>,CODE,<current a-b-c>,<new a-b-c>*CS". Modifies line in place. */
static bool parse_line(char *line, LinkCommand *out)
{
  size_t len = strlen(line);
  if ((len < 4U) || (line[0] != '$') || (line[len - 3U] != '*'))
  {
    return false;
  }
  int hi = hex_val(line[len - 2U]);
  int lo = hex_val(line[len - 1U]);
  if ((hi < 0) || (lo < 0))
  {
    return false;
  }
  char *payload = &line[1];
  size_t payload_len = len - 4U;
  if (checksum(payload, payload_len) != (uint8_t)((hi << 4) | lo))
  {
    return false;
  }
  payload[payload_len] = '\0';

  /* Split into at most 5 fields: CMD,<id>,<kind>[,<current>,<new>] */
  char *field[5] = { 0 };
  uint32_t count = 0U;
  char *p = payload;
  while ((p != NULL) && (count < 5U))
  {
    field[count++] = p;
    p = strchr(p, ',');
    if (p != NULL)
    {
      *p++ = '\0';
    }
  }
  if ((p != NULL) || (count < 3U) || (strcmp(field[0], "CMD") != 0) || !id_valid(field[1]))
  {
    return false;  /* too many fields, too few, wrong type or bad id */
  }

  memset(out, 0, sizeof(*out));
  if ((count == 3U) && (strcmp(field[2], "LOCKOUT") == 0))
  {
    out->kind = CMD_LOCKOUT;
  }
  else if ((count == 3U) && (strcmp(field[2], "SILENCE") == 0))
  {
    out->kind = CMD_SILENCE;
  }
  else if ((count == 5U) && (strcmp(field[2], "CODE") == 0) &&
           parse_code(field[3], out->current_code) && parse_code(field[4], out->new_code))
  {
    out->kind = CMD_SET_CODE;
  }
  else
  {
    memset(out, 0, sizeof(*out));
    return false;
  }
  (void)strcpy(out->id, field[1]);
  return true;
}

bool Link_Poll(LinkCommand *out)
{
  /* Watchdog: if reception ever stopped (e.g. an error path that did not
   * re-arm), start it again. The ISR re-arms before returning, so READY is
   * never seen here during normal operation. */
  if (huart1.RxState == HAL_UART_STATE_READY)
  {
    rx_arm();
  }

  while (rx_tail != rx_head)
  {
    char c = (char)rx_ring[rx_tail];
    rx_tail = (rx_tail + 1U) % RX_RING_SIZE;

    if (c == '\r')
    {
      continue;
    }
    if (c == '$')
    {
      /* Start of a frame: drop anything before it (e.g. a 0xFF glitch when
       * the ESP32 resets), so noise can never corrupt the next command. */
      line_len = 0U;
      line_overflow = false;
    }
    else if ((c != '\n') && (((uint8_t)c < 0x20U) || ((uint8_t)c > 0x7EU)))
    {
      continue;  /* frames are printable ASCII only */
    }
    if (c != '\n')
    {
      if (line_len < LINE_MAX)
      {
        line_buf[line_len++] = c;
      }
      else
      {
        line_overflow = true;
      }
      continue;
    }

    line_buf[line_len] = '\0';
    bool overflow = line_overflow;
    line_len = 0U;
    line_overflow = false;

    if (overflow)
    {
      printf("[LINK] rx line too long, dropped\r\n");
      continue;
    }
    bool ok = parse_line(line_buf, out);
    memset(line_buf, 0, sizeof(line_buf));  /* may have held vault codes */
    if (ok)
    {
      return true;  /* remaining bytes are handled on the next call */
    }
    printf("[LINK] rx invalid line dropped\r\n");
  }
  return false;
}
