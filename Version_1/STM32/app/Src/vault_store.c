/* vault_store.c - Append-only records in two flash sectors.
 *
 * Each record is 2 words: w0 = data, w1 = ~w0 (integrity check).
 * Records are appended until the sector is full, then the sector is erased
 * (about 1-2 s CPU stall, only after ~16000 writes).
 *
 *   State log, sector 7: w0 = 0x5641 ("VA") << 16 | failed << 8 | kind
 *   Code log,  sector 6: w0 = 0xC5 << 24 | n1 << 16 | n2 << 8 | n3
 *
 * Note: STM32CubeIDE programming only erases the sectors the program uses,
 * so saved data survives re-flashing. To clear it (back to the default code
 * in vault_config.h), do a "Full chip erase" in STM32CubeProgrammer. */
#include "vault_store.h"

#include "main.h"

#define ERASED_WORD   0xFFFFFFFFUL
#define STATE_MAGIC   0x5641UL
#define CODE_MAGIC    0xC5UL

/* Linker symbols: end of the program image in flash. */
extern uint32_t _sidata;
extern uint32_t _sdata;
extern uint32_t _edata;

typedef struct
{
  uint32_t addr;
  uint32_t size;
  uint32_t sector;
  bool (*valid)(uint32_t w0);
  bool     ok;
  uint32_t next;
  bool     has_last;
  uint32_t last_w0;
} FlashLog;

static bool state_valid(uint32_t w0)
{
  return ((w0 >> 16) == STATE_MAGIC) && ((w0 & 0xFFUL) <= (uint32_t)PERSIST_ALARM);
}

static bool code_valid(uint32_t w0)
{
  return ((w0 >> 24) == CODE_MAGIC) && (((w0 >> 16) & 0xFFUL) <= 99UL) &&
         (((w0 >> 8) & 0xFFUL) <= 99UL) && ((w0 & 0xFFUL) <= 99UL);
}

static FlashLog state_log = { 0x08060000UL, 0x20000UL, FLASH_SECTOR_7, state_valid, false, 0U, false, 0U };
static FlashLog code_log  = { 0x08040000UL, 0x20000UL, FLASH_SECTOR_6, code_valid,  false, 0U, false, 0U };

static void log_scan(FlashLog *log, uint32_t image_end)
{
  log->ok = (image_end <= log->addr);  /* never touch a sector holding program code */
  log->has_last = false;
  log->next = log->addr;
  if (!log->ok)
  {
    return;
  }
  uint32_t end = log->addr + log->size;
  uint32_t addr = log->addr;
  while (addr < end)
  {
    uint32_t w0 = *(volatile const uint32_t *)addr;
    uint32_t w1 = *(volatile const uint32_t *)(addr + 4U);
    if ((w0 == ERASED_WORD) && (w1 == ERASED_WORD))
    {
      break;
    }
    if ((w1 == ~w0) && log->valid(w0))
    {
      log->last_w0 = w0;
      log->has_last = true;
    }
    addr += 8U;
  }
  log->next = addr;
}

static bool log_append(FlashLog *log, uint32_t w0)
{
  if (!log->ok)
  {
    return false;
  }
  if (log->has_last && (w0 == log->last_w0))
  {
    return true;
  }

  HAL_FLASH_Unlock();
  __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_EOP | FLASH_FLAG_OPERR | FLASH_FLAG_WRPERR |
                         FLASH_FLAG_PGAERR | FLASH_FLAG_PGPERR | FLASH_FLAG_PGSERR);

  bool ok = true;
  if ((log->next + 8U) > (log->addr + log->size))
  {
    FLASH_EraseInitTypeDef erase = { 0 };
    uint32_t sector_error = 0U;
    erase.TypeErase = FLASH_TYPEERASE_SECTORS;
    erase.Banks = FLASH_BANK_1;
    erase.Sector = log->sector;
    erase.NbSectors = 1U;
    erase.VoltageRange = FLASH_VOLTAGE_RANGE_3;
    ok = (HAL_FLASHEx_Erase(&erase, &sector_error) == HAL_OK);
    log->next = log->addr;
  }
  if (ok)
  {
    ok = (HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, log->next, w0) == HAL_OK) &&
         (HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, log->next + 4U, ~w0) == HAL_OK);
  }
  HAL_FLASH_Lock();

  /* HAL_FLASH_Program checks the flash error flags. No read-back here: the
   * flash data cache may still hold the erased value of this slot. */
  log->next += 8U;  /* skip this slot even if it failed */
  if (ok)
  {
    log->last_w0 = w0;
    log->has_last = true;
  }
  return ok;
}

bool Store_Init(VaultPersist *out)
{
  uint32_t image_end = (uint32_t)&_sidata + ((uint32_t)&_edata - (uint32_t)&_sdata);
  log_scan(&state_log, image_end);
  log_scan(&code_log, image_end);

  out->failed = 0U;
  out->kind = PERSIST_NONE;
  if (state_log.has_last)
  {
    out->failed = (uint8_t)((state_log.last_w0 >> 8) & 0xFFUL);
    out->kind = (PersistKind)(state_log.last_w0 & 0xFFUL);
  }
  return state_log.ok && code_log.ok;
}

void Store_Save(uint8_t failed, PersistKind kind)
{
  uint32_t w0 = (STATE_MAGIC << 16) | ((uint32_t)failed << 8) | (uint32_t)kind;
  if (!state_log.has_last && (w0 == ((STATE_MAGIC << 16) | (uint32_t)PERSIST_NONE)))
  {
    return;  /* nothing saved yet and nothing to save */
  }
  (void)log_append(&state_log, w0);
}

bool Store_LoadCode(uint8_t code[3])
{
  if (!code_log.has_last)
  {
    return false;
  }
  code[0] = (uint8_t)((code_log.last_w0 >> 16) & 0xFFUL);
  code[1] = (uint8_t)((code_log.last_w0 >> 8) & 0xFFUL);
  code[2] = (uint8_t)(code_log.last_w0 & 0xFFUL);
  return true;
}

bool Store_SaveCode(const uint8_t code[3])
{
  if ((code[0] > 99U) || (code[1] > 99U) || (code[2] > 99U))
  {
    return false;
  }
  uint32_t w0 = (CODE_MAGIC << 24) | ((uint32_t)code[0] << 16) | ((uint32_t)code[1] << 8) | (uint32_t)code[2];
  return log_append(&code_log, w0);
}
