/** Shared constants for the vault data contract (see Version_2/README.md). */
export const VAULT_ID = "vault-01";

/** Status older than this is treated as OFFLINE (gateway writes at least every 10 s). */
export const STATUS_STALE_MS = 30_000;
/** A command not picked up and answered within this time must not execute. */
export const COMMAND_TTL_MS = 30_000;
/** Extra time before an unanswered command is shown / recorded as failed. */
export const COMMAND_GRACE_MS = 15_000;

export const MAX_FAILED_ATTEMPTS = 3;
export const CODE_LENGTH = 3;

export const vaultPaths = {
  admin: (uid: string) => `admins/${uid}`,
  status: `vaults/${VAULT_ID}/status`,
  events: `vaults/${VAULT_ID}/events`,
  dial: `vaults/${VAULT_ID}/dial`,
  vibration: `vaults/${VAULT_ID}/vibration`,
  commands: `vaults/${VAULT_ID}/commands`,
  /** Device-only. Holds the codes of a pending code change until the gateway delivers it. */
  secret: (commandId: string) => `deviceSecrets/${VAULT_ID}/${commandId}`,
  secrets: `deviceSecrets/${VAULT_ID}`,
} as const;
