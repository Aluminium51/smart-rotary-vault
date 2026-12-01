/* vault_app.c - Vault state machine (Plan/STATE_MACHINE.md).
 *
 * States: BOOT -> LOCKED <-> ENTERING -> UNLOCKED, LOCKOUT, ALARM.
 * The STM32 is the only authority on the physical vault. Remote commands
 * (LOCKOUT, SILENCE) are requests: each is executed or rejected here and
 * answered with an ACK. There is no remote unlock. */
#include "vault_app.h"

#include <stdio.h>
#include <string.h>

#include "main.h"
#include "vault_config.h"
#include "vault_hw.h"
#include "vault_link.h"
#include "vault_store.h"

extern UART_HandleTypeDef huart2;

typedef enum
{
  ST_BOOT,
  ST_LOCKED,
  ST_ENTERING,
  ST_UNLOCKED,
  ST_LOCKOUT,
  ST_ALARM
} VaultState;

static const char *const k_state_names[] = {
  "BOOT", "LOCKED", "ENTERING", "UNLOCKED", "LOCKOUT", "ALARM"
};

/* Active code: loaded from flash at boot, or the default from vault_config.h
 * until a code is set from the web. Never printed or transmitted. */
static const uint8_t k_default_code[VAULT_CODE_LEN] = VAULT_CODE;
static uint8_t s_code[VAULT_CODE_LEN];

#define RECENT_CMDS 8U

typedef struct
{
  char id[LINK_CMD_ID_MAX + 1U];
  bool executed;
  const char *reason;
} CmdRecord;

typedef struct
{
  VaultState state;
  uint8_t  failed;

  /* combination entry (used in ENTERING and ALARM) */
  uint8_t  entry[VAULT_CODE_LEN];
  uint8_t  entry_count;
  int32_t  dial;
  bool     entry_active;
  uint32_t last_input_tick;

  uint32_t unlocked_tick;
  uint32_t lockout_start;
  uint32_t lockout_ms;
  bool     lockout_remote;

  bool     alarm_silenced;
  bool     alarm_blocked;
  uint32_t alarm_block_start;

  uint32_t servo_tick;

  /* live dial report ($DL) - owner decision 2026-12-01: number shown on web */
  int8_t   dial_dir;        /* +1 CW, -1 CCW, 0 idle */
  bool     dial_dirty;
  uint32_t dial_sent_tick;
  uint32_t last_turn_tick;

  bool     status_dirty;
  uint32_t last_status_tick;

  CmdRecord recent[RECENT_CMDS];
  uint32_t  recent_next;
} Vault;

static Vault v;

/* ======================================================================= */
/* printf -> USART2 (ST-LINK virtual COM port, COM3)                       */
/* ======================================================================= */
int __io_putchar(int ch)
{
  uint8_t c = (uint8_t)ch;
  (void)HAL_UART_Transmit(&huart2, &c, 1U, HAL_MAX_DELAY);
  return ch;
}

/* ======================================================================= */
/* HAL callbacks                                                           */
/* ======================================================================= */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
  if (GPIO_Pin == TAMPER_Pin)
  {
    Hw_TamperIsr();
  }
  /* ENC_SW (PB5) also fires EXTI; the switch is polled, so ignore it here. */
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART1)
  {
    Link_RxIsr();
  }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART1)
  {
    Link_ErrorIsr();
  }
}

/* ======================================================================= */
/* Helpers                                                                 */
/* ======================================================================= */
static void go(VaultState next)
{
  if (next != v.state)
  {
    printf("[VAULT] %s -> %s\r\n", k_state_names[v.state], k_state_names[next]);
  }
  v.state = next;
  v.status_dirty = true;
}

static void event(const char *name)
{
  printf("[VAULT] event %s\r\n", name);
  Link_SendEvent(name);
}

static void persist(void)
{
  PersistKind kind = PERSIST_NONE;
  if (v.state == ST_ALARM)
  {
    kind = PERSIST_ALARM;
  }
  else if (v.state == ST_LOCKOUT)
  {
    kind = v.lockout_remote ? PERSIST_LOCKOUT_REMOTE : PERSIST_LOCKOUT_LOCAL;
  }
  Store_Save(v.failed, kind);
}

static void servo(bool locked, uint32_t now)
{
  uint32_t pulse = Hw_ServoSet(locked);
  v.servo_tick = now;  /* servo vibration can trigger KY-002 */
  printf("[SERVO] %s (%lu us)\r\n", locked ? "LOCK" : "UNLOCK", pulse);
}

static bool tamper_masked(uint32_t now)
{
  return (now - v.servo_tick) < VAULT_SERVO_TAMPER_MASK_MS;
}

static void entry_reset(void)
{
  v.entry_count = 0U;
  v.dial = 0;
  v.entry_active = false;
  v.status_dirty = true;
  v.dial_dir = 0;
  v.dial_dirty = true;
}

static void entry_turn(int32_t steps, uint32_t now)
{
  v.dial = ((v.dial + steps) % VAULT_DIAL_SIZE + VAULT_DIAL_SIZE) % VAULT_DIAL_SIZE;
  v.entry_active = true;
  v.last_input_tick = now;
  v.dial_dir = (steps > 0) ? 1 : -1;
  v.last_turn_tick = now;
  v.dial_dirty = true;
  Hw_BuzzerPlay(TONE_TICK);
#if VAULT_DEBUG_DIAL
  printf("[DIAL] number %u: %ld\r\n", v.entry_count + 1U, v.dial);
#endif
}

/* Stores the current dial number. Returns true when the code is complete. */
static bool entry_confirm(uint32_t now)
{
  v.entry[v.entry_count] = (uint8_t)v.dial;
  v.entry_count++;
  v.dial = 0;
  v.dial_dir = 0;
  v.dial_dirty = true;
  v.entry_active = true;
  v.last_input_tick = now;
  v.status_dirty = true;
  printf("[VAULT] number %u/%u entered\r\n", v.entry_count, VAULT_CODE_LEN);
  if (v.entry_count < VAULT_CODE_LEN)
  {
    Hw_BuzzerPlay(TONE_CLICK);
    return false;
  }
  return true;
}

static bool code_equals(const uint8_t candidate[VAULT_CODE_LEN])
{
  uint8_t diff = 0U;
  for (uint32_t i = 0U; i < VAULT_CODE_LEN; i++)  /* no early exit */
  {
    diff |= (uint8_t)(candidate[i] ^ s_code[i]);
  }
  return diff == 0U;
}

static bool entry_matches(void)
{
  return code_equals(v.entry);
}

static bool entry_timed_out(uint32_t now)
{
  return v.entry_active && ((now - v.last_input_tick) >= VAULT_ENTRY_TIMEOUT_MS);
}

static void start_lockout(bool remote, uint32_t now, const char *event_name)
{
  servo(true, now);
  entry_reset();
  v.lockout_start = now;
  v.lockout_ms = remote ? VAULT_REMOTE_LOCKOUT_MS : VAULT_LOCKOUT_MS;
  v.lockout_remote = remote;
  Hw_BuzzerPlay(TONE_ERROR);
  go(ST_LOCKOUT);
  persist();
  event(event_name);
}

static void start_alarm(uint32_t now, const char *event_name)
{
  servo(true, now);
  entry_reset();
  v.alarm_silenced = false;
  /* Already at the attempt limit (from LOCKOUT, or restored after a reset):
   * keep the knob blocked so a reset never gives extra guesses. */
  v.alarm_blocked = (v.failed >= VAULT_MAX_ATTEMPTS);
  v.alarm_block_start = now;
  Hw_BuzzerSetAlarm(true);
  go(ST_ALARM);
  persist();
  event(event_name);
}

static uint32_t remaining_s(uint32_t now)
{
  uint32_t start = 0U;
  uint32_t total = 0U;
  if (v.state == ST_LOCKOUT)
  {
    start = v.lockout_start;
    total = v.lockout_ms;
  }
  else if ((v.state == ST_ALARM) && v.alarm_blocked)
  {
    start = v.alarm_block_start;
    total = VAULT_ALARM_BLOCK_MS;
  }
  uint32_t elapsed = now - start;
  return (elapsed >= total) ? 0U : ((total - elapsed) + 999U) / 1000U;
}

/* ======================================================================= */
/* State handlers                                                          */
/* ======================================================================= */
static void on_code_entered(uint32_t now)
{
  bool ok = entry_matches();
  entry_reset();

  if (v.state == ST_ENTERING)
  {
    if (ok)
    {
      v.failed = 0U;
      servo(false, now);
      Hw_BuzzerPlay(TONE_UNLOCK);
      v.unlocked_tick = now;
      go(ST_UNLOCKED);
      persist();
      event("UNLOCK_OK");
      return;
    }
    v.failed++;
    event("AUTH_FAIL");
    if (v.failed >= VAULT_MAX_ATTEMPTS)
    {
      start_lockout(false, now, "LOCKOUT_START");
    }
    else
    {
      Hw_BuzzerPlay(TONE_ERROR);
      go(ST_LOCKED);
      persist();
    }
    return;
  }

  /* ST_ALARM: a correct code clears the alarm but never unlocks. */
  if (ok)
  {
    v.failed = 0U;
    Hw_BuzzerSetAlarm(false);
    Hw_BuzzerPlay(TONE_OK);
    go(ST_LOCKED);
    persist();
    event("ALARM_CLEARED");
    return;
  }
  v.failed++;
  Hw_BuzzerPlay(TONE_ERROR);
  event("AUTH_FAIL");
  if (v.failed >= VAULT_MAX_ATTEMPTS)
  {
    v.alarm_blocked = true;
    v.alarm_block_start = now;
    event("ENTRY_BLOCKED");
  }
  v.status_dirty = true;
  persist();
}

static void handle_entry_input(int32_t steps, bool press, uint32_t now)
{
  if (steps != 0)
  {
    entry_turn(steps, now);
  }
  if (press && entry_confirm(now))
  {
    on_code_entered(now);
  }
}

static void step_state(int32_t steps, bool press, bool tamper, uint32_t now)
{
  switch (v.state)
  {
    case ST_LOCKED:
      if (tamper)
      {
        start_alarm(now, "TAMPER");
      }
      else if (steps != 0)
      {
        /* Only turning starts a code. A press alone is ignored so that
         * pressing the knob on a locked vault never counts as a wrong code. */
        entry_reset();
        go(ST_ENTERING);
        event("ENTRY_START");
        handle_entry_input(steps, false, now);
      }
      else if (press)
      {
        printf("[VAULT] locked - turn the knob to start a code\r\n");
      }
      break;

    case ST_ENTERING:
      if (tamper)
      {
        start_alarm(now, "TAMPER");
      }
      else
      {
        handle_entry_input(steps, press, now);
        if ((v.state == ST_ENTERING) && entry_timed_out(now))
        {
          entry_reset();
          go(ST_LOCKED);
          event("ENTRY_TIMEOUT");
        }
      }
      break;

    case ST_UNLOCKED:
      /* Tamper is ignored: opening the door and the servo cause vibration.
       * Turning is ignored. Any press, or the auto-relock timer, locks. */
      if (press || ((now - v.unlocked_tick) >= VAULT_AUTO_RELOCK_MS))
      {
        servo(true, now);
        Hw_BuzzerPlay(TONE_LOCK);
        go(ST_LOCKED);
        event("RELOCKED");
      }
      break;

    case ST_LOCKOUT:
      if (tamper)
      {
        start_alarm(now, "TAMPER");
      }
      else if ((now - v.lockout_start) >= v.lockout_ms)
      {
        v.failed = 0U;
        go(ST_LOCKED);
        persist();
        event("LOCKOUT_END");
      }
      break;

    case ST_ALARM:
      if (tamper && v.alarm_silenced)
      {
        v.alarm_silenced = false;  /* new attack re-sounds a silenced alarm */
        Hw_BuzzerSetAlarm(true);
        v.status_dirty = true;
        event("TAMPER");
      }
      if (v.alarm_blocked)
      {
        if ((now - v.alarm_block_start) >= VAULT_ALARM_BLOCK_MS)
        {
          v.alarm_blocked = false;
          v.failed = 0U;
          v.status_dirty = true;
          persist();
          event("ENTRY_UNBLOCKED");
        }
      }
      else
      {
        /* Same rule as LOCKED: a code starts with turning, never a bare press. */
        bool count_press = press && (v.entry_active || (steps != 0));
        if (press && !count_press)
        {
          printf("[VAULT] alarm - turn the knob to enter the code\r\n");
        }
        handle_entry_input(steps, count_press, now);
        if ((v.state == ST_ALARM) && entry_timed_out(now))
        {
          entry_reset();
        }
      }
      break;

    default:
      break;
  }
}

/* ======================================================================= */
/* Remote commands                                                         */
/* ======================================================================= */
static void handle_command(const LinkCommand *cmd, uint32_t now)
{
  /* Duplicate ID: resend the original answer, never execute twice. */
  for (uint32_t i = 0U; i < RECENT_CMDS; i++)
  {
    if ((v.recent[i].id[0] != '\0') && (strcmp(v.recent[i].id, cmd->id) == 0))
    {
      printf("[VAULT] duplicate command %s\r\n", cmd->id);
      Link_SendAck(cmd->id, v.recent[i].executed, v.recent[i].reason);
      return;
    }
  }

  bool executed = false;
  const char *reason = "OK";

  if (cmd->kind == CMD_LOCKOUT)
  {
    if ((v.state == ST_LOCKED) || (v.state == ST_ENTERING) || (v.state == ST_UNLOCKED))
    {
      start_lockout(true, now, "REMOTE_LOCKOUT");
      executed = true;
    }
    else if (v.state == ST_LOCKOUT)
    {
      reason = "ALREADY_LOCKOUT";
    }
    else if (v.state == ST_ALARM)
    {
      reason = "IN_ALARM";
    }
    else
    {
      reason = "BUSY";
    }
  }
  else if (cmd->kind == CMD_SET_CODE)
  {
    /* Needs the CURRENT code, checked here, so a web login alone can never
     * take over the vault. A wrong current code counts as a failed attempt. */
    if (v.state != ST_LOCKED)
    {
      reason = "NOT_LOCKED";
    }
    else if (!code_equals(cmd->current_code))
    {
      reason = "WRONG_CODE";
      v.failed++;
      event("AUTH_FAIL");
      if (v.failed >= VAULT_MAX_ATTEMPTS)
      {
        start_lockout(false, now, "LOCKOUT_START");
      }
      else
      {
        Hw_BuzzerPlay(TONE_ERROR);
        v.status_dirty = true;
        persist();
      }
    }
    else if (!Store_SaveCode(cmd->new_code))
    {
      reason = "STORE_FAILED";  /* old code stays active */
    }
    else
    {
      memcpy(s_code, cmd->new_code, sizeof(s_code));
      v.failed = 0U;
      v.status_dirty = true;
      persist();
      Hw_BuzzerPlay(TONE_OK);
      event("CODE_CHANGED");
      executed = true;
    }
  }
  else /* CMD_SILENCE */
  {
    if (v.state == ST_ALARM)
    {
      if (!v.alarm_silenced)
      {
        v.alarm_silenced = true;
        Hw_BuzzerSetAlarm(false);
        v.status_dirty = true;
        event("ALARM_SILENCED");
      }
      executed = true;
    }
    else
    {
      reason = "NOT_IN_ALARM";
    }
  }

  CmdRecord *rec = &v.recent[v.recent_next];
  v.recent_next = (v.recent_next + 1U) % RECENT_CMDS;
  (void)strcpy(rec->id, cmd->id);
  rec->executed = executed;
  rec->reason = reason;

  Link_SendAck(cmd->id, executed, reason);
}

/* ======================================================================= */
/* Status + LED                                                            */
/* ======================================================================= */
static void report_status(uint32_t now)
{
  if (!v.status_dirty && ((now - v.last_status_tick) < VAULT_STATUS_HEARTBEAT_MS))
  {
    return;
  }
  LinkStatus s;
  s.state = k_state_names[v.state];
  s.failed = v.failed;
  s.alarm = (v.state == ST_ALARM);
  s.silenced = v.alarm_silenced && (v.state == ST_ALARM);
  s.entry_count = v.entry_count;
  s.remaining_s = remaining_s(now);
  Link_SendStatus(&s);
  v.status_dirty = false;
  v.last_status_tick = now;
}

/* Live dial number + direction for the web (throttled). IDLE is sent once
 * the knob has been still for VAULT_DIAL_IDLE_MS. */
static void report_dial(uint32_t now)
{
  if ((v.dial_dir != 0) && ((now - v.last_turn_tick) >= VAULT_DIAL_IDLE_MS))
  {
    v.dial_dir = 0;
    v.dial_dirty = true;
  }
  if (v.dial_dirty && ((now - v.dial_sent_tick) >= VAULT_DIAL_REPORT_MS))
  {
    Link_SendDial(v.dial, v.dial_dir);
    v.dial_dirty = false;
    v.dial_sent_tick = now;
  }
}

/* Vibration graph: one sample every VAULT_VIB_SAMPLE_MS, a $VB batch every
 * VAULT_VIB_SAMPLES samples. Raw sensor activity (also while unlocked or
 * while the servo moves), so the web can show what reaches the trigger. */
static void report_vibration(uint32_t now)
{
  static uint8_t samples[VAULT_VIB_SAMPLES];
  static uint32_t count;
  static uint32_t last_tick;

  if ((now - last_tick) < VAULT_VIB_SAMPLE_MS)
  {
    return;
  }
  last_tick = now;
  bool triggered = false;
  uint32_t edges = Hw_TamperTakeSample(&triggered);
  if (triggered && (edges < VAULT_TAMPER_MIN_EDGES))
  {
    edges = VAULT_TAMPER_MIN_EDGES;  /* counting stopped at the mask */
  }
  samples[count++] = (uint8_t)((edges > 99U) ? 99U : edges);
  if (count >= VAULT_VIB_SAMPLES)
  {
    Link_SendVibration(VAULT_TAMPER_MIN_EDGES, VAULT_TAMPER_WINDOW_MS, VAULT_VIB_SAMPLE_MS, samples, count);
    count = 0U;
  }
}

static void update_led(uint32_t now)
{
  switch (v.state)
  {
    case ST_ENTERING:
    case ST_UNLOCKED: Hw_Led(true); break;
    case ST_LOCKOUT:  Hw_Led(((now / 500U) % 2U) == 0U); break;  /* 1 Hz */
    case ST_ALARM:    Hw_Led(((now / 125U) % 2U) == 0U); break;  /* 4 Hz */
    default:          Hw_Led(false); break;
  }
}

/* ======================================================================= */
/* Public                                                                  */
/* ======================================================================= */
void Vault_Init(void)
{
  setvbuf(stdout, NULL, _IONBF, 0);
  printf("\r\n[VAULT] Smart Rotary Vault V1 boot, SYSCLK=%lu Hz\r\n", HAL_RCC_GetSysClockFreq());

  memset(&v, 0, sizeof(v));
  v.state = ST_BOOT;

  Hw_Init();
  uint32_t now = HAL_GetTick();
  servo(true, now);  /* fail-safe: LOCK on every boot (also logs it) */

  Link_Init();

  VaultPersist saved;
  if (!Store_Init(&saved))
  {
    printf("[VAULT] WARNING: flash storage disabled (program overlaps sector 6/7)\r\n");
  }
  if (Store_LoadCode(s_code))
  {
    printf("[VAULT] code: loaded from flash (set from web)\r\n");
  }
  else
  {
    memcpy(s_code, k_default_code, sizeof(s_code));
    printf("[VAULT] code: default from vault_config.h\r\n");
  }
  v.failed = (saved.failed > VAULT_MAX_ATTEMPTS) ? VAULT_MAX_ATTEMPTS : saved.failed;
  printf("[VAULT] restored failed=%u kind=%d\r\n", v.failed, (int)saved.kind);

  event("BOOT");
  switch (saved.kind)
  {
    case PERSIST_ALARM:
      /* The alarm survives a reset, but the RESET button silences it:
       * still ALARM (locked, LED fast blink, code needed to clear), no sound.
       * A new tamper re-sounds it (see ST_ALARM in step_state). */
      start_alarm(now, "ALARM_RESTORED");
      v.alarm_silenced = true;
      Hw_BuzzerSetAlarm(false);
      v.status_dirty = true;
      printf("[VAULT] alarm restored SILENCED by reset - new tamper re-sounds it\r\n");
      event("ALARM_SILENCED");
      break;
    case PERSIST_LOCKOUT_REMOTE:
      start_lockout(true, now, "LOCKOUT_RESTORED");
      break;
    case PERSIST_LOCKOUT_LOCAL:
      start_lockout(false, now, "LOCKOUT_RESTORED");
      break;
    default:
      if (v.failed >= VAULT_MAX_ATTEMPTS)
      {
        start_lockout(false, now, "LOCKOUT_RESTORED");
      }
      else
      {
        go(ST_LOCKED);
      }
      break;
  }
}

void Vault_Loop(void)
{
  uint32_t now = HAL_GetTick();

  int32_t steps = Hw_EncoderTakeSteps();
  bool press = Hw_ButtonPressed();
  bool tamper = Hw_TamperTake();
  if (press)
  {
    printf("[KNOB] press (state %s)\r\n", k_state_names[v.state]);
  }
  if (tamper)
  {
    printf("[TAMPER] detected%s\r\n", tamper_masked(now) ? " - ignored (servo moving)" : "");
    if (tamper_masked(now))
    {
      tamper = false;
    }
  }

  step_state(steps, press, tamper, now);

  LinkCommand cmd;
  if (Link_Poll(&cmd))
  {
    printf("[VAULT] command %s %s\r\n", cmd.id,
           (cmd.kind == CMD_LOCKOUT) ? "LOCKOUT" : (cmd.kind == CMD_SILENCE) ? "SILENCE" : "CODE");
    handle_command(&cmd, HAL_GetTick());
    memset(&cmd, 0, sizeof(cmd));  /* wipe codes from RAM */
  }

  report_status(now);
  report_dial(now);
  report_vibration(now);
  Hw_BuzzerPoll();
  update_led(now);
}
