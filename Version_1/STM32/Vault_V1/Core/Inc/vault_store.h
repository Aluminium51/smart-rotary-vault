/* vault_store.h - Keeps data across resets in STM32 flash.
 *   sector 7 (0x08060000): lockout / alarm / failed count
 *   sector 6 (0x08040000): the vault code (set from the web) */
#ifndef VAULT_STORE_H
#define VAULT_STORE_H

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
  PERSIST_NONE = 0,
  PERSIST_LOCKOUT_LOCAL = 1,
  PERSIST_LOCKOUT_REMOTE = 2,
  PERSIST_ALARM = 3
} PersistKind;

typedef struct
{
  uint8_t failed;
  PersistKind kind;
} VaultPersist;

/* Reads the last saved records. Returns false if storage is unavailable
 * (then *out is {0, PERSIST_NONE}). */
bool Store_Init(VaultPersist *out);

/* Appends a state record if it differs from the last one. */
void Store_Save(uint8_t failed, PersistKind kind);

/* Vault code (3 numbers, 0..99). Load returns false when none was ever saved. */
bool Store_LoadCode(uint8_t code[3]);
bool Store_SaveCode(const uint8_t code[3]);

#endif /* VAULT_STORE_H */
