/** State reported by the STM32 (via the ESP32 gateway). UNKNOWN = gateway has no controller data. */
export type DeviceState = "UNKNOWN" | "LOCKED" | "ENTERING" | "UNLOCKED" | "LOCKOUT" | "ALARM";
export type VaultMode = "locked" | "unlocked" | "alarm" | "lockout";
export type Connection = "online" | "offline";
export type Direction = "CW" | "CCW" | "IDLE";
export type Severity = "info" | "warning" | "critical";
export type EventType = "access" | "authentication" | "tamper" | "connection" | "command";
/** "code" = change the vault code (needs the current code; codes never stored in readable paths). */
export type CommandKind = "lockout" | "silence" | "code";
export type VaultCode = [number, number, number];
export type CommandStatus = "pending" | "acknowledged" | "executed" | "rejected" | "failed";

/** Latest status at vaults/{vaultId}/status, validated. */
export interface VaultStatus {
  state: DeviceState;
  failed: number;
  alarm: boolean;
  silenced: boolean;
  /** How many code numbers have been entered. Never the numbers themselves. */
  entry: number;
  remainingS: number;
  /** STM32 <-> ESP32 UART link as seen by the gateway. */
  controllerLink: Connection;
  rssi: number | null;
  /** Server timestamp (ms) of the last gateway write. */
  updatedAt: number;
}

/** Live dial at vaults/{vaultId}/dial. Owner decision 2026-12-01: the dial
 * number is shown in real time (it reveals the code while it is entered). */
export interface VaultDial {
  position: number;
  direction: Direction;
  updatedAt: number;
}

/** One batch of KY-002 vibration samples at vaults/{vaultId}/vibration.
 * The sensor is on/off: a sample is the number of pulses in periodMs.
 * Tamper triggers when >= threshold pulses arrive within windowMs. */
export interface VibrationBatch {
  threshold: number;
  windowMs: number;
  periodMs: number;
  samples: number[];
  /** Server time (ms) when the batch was written = end of the last sample. */
  at: number;
}

export interface VibrationConfig { threshold: number; windowMs: number; periodMs: number }
/** Pulses in one sample period ending at t. */
export interface VibrationPoint { t: number; pulses: number }
/** Chart point: pulses within the trigger window ending at t. */
export interface VibrationLevel { t: number; level: number }

/** What the 3D/2D vault views need, after staleness is applied. */
export interface VaultView {
  mode: VaultMode;
  connection: Connection;
  entry: number;
  position: number;
  direction: Direction;
}

export interface SecurityEvent {
  id: string;
  at: string;
  type: EventType;
  severity: Severity;
  title: string;
  detail: string;
  /** Raw device event name, e.g. TAMPER. */
  name: string;
}

export interface RemoteCommand {
  id: string;
  kind: CommandKind;
  status: CommandStatus;
  reason: string;
  createdAt: string;
  expiresAt: number;
  requestedByEmail: string;
}

export type CommandRequest =
  | { kind: "lockout" }
  | { kind: "silence" }
  | { kind: "code"; current: VaultCode; next: VaultCode };

export type CommandRequestResult =
  | { ok: true; id: string }
  | { ok: false; code: string; message: string };
