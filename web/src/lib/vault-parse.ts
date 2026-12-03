/* Validation and mapping of untrusted Firebase data into typed UI models.
 * Pure functions (no Firebase imports) so they can run on the server, in the
 * browser and in node:test. */
import type {
  CommandKind, CommandRequest, CommandStatus, DeviceState, Direction, EventType, RemoteCommand, SecurityEvent, Severity, VaultCode, VaultDial, VaultMode, VaultStatus, VaultView,
  VibrationBatch, VibrationConfig, VibrationLevel, VibrationPoint,
} from "../types/vault.ts";
import { COMMAND_GRACE_MS, STATUS_STALE_MS } from "./vault-constants.ts";

const DEVICE_STATES: readonly DeviceState[] = ["UNKNOWN", "LOCKED", "ENTERING", "UNLOCKED", "LOCKOUT", "ALARM"];
const COMMAND_STATUSES: readonly CommandStatus[] = ["pending", "acknowledged", "executed", "rejected", "failed"];
const COMMAND_KINDS: readonly CommandKind[] = ["lockout", "code"];
const EVENT_NAME = /^[A-Z0-9_]{1,32}$/;
const SAFE_ID = /^[A-Za-z0-9_-]{1,40}$/;

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === "object" && value !== null && !Array.isArray(value);
}

function intInRange(value: unknown, min: number, max: number): number | null {
  return typeof value === "number" && Number.isInteger(value) && value >= min && value <= max ? value : null;
}

function timestamp(value: unknown): number | null {
  return typeof value === "number" && Number.isFinite(value) && value > 0 ? value : null;
}

function oneOf<T extends string>(value: unknown, allowed: readonly T[]): T | null {
  return typeof value === "string" && (allowed as readonly string[]).includes(value) ? (value as T) : null;
}

/* ------------------------------------------------------------------ status */

export function parseStatus(raw: unknown): VaultStatus | null {
  if (!isRecord(raw)) return null;
  const state = oneOf(raw.state, DEVICE_STATES);
  const failed = intInRange(raw.failed, 0, 9);
  const entry = intInRange(raw.entry, 0, 9);
  const remainingS = intInRange(raw.remaining, 0, 86_400);
  const updatedAt = timestamp(raw.updatedAt);
  if (state === null || failed === null || entry === null || remainingS === null || updatedAt === null) return null;
  if (typeof raw.alarm !== "boolean") return null;
  if (raw.stm32 !== "up" && raw.stm32 !== "down") return null;
  return {
    state,
    failed,
    alarm: raw.alarm,
    entry,
    remainingS,
    controllerLink: raw.stm32 === "up" ? "online" : "offline",
    rssi: typeof raw.rssi === "number" && Number.isFinite(raw.rssi) ? raw.rssi : null,
    updatedAt,
  };
}

/** Gateway wrote recently AND the STM32 link is up AND the controller state is known. */
export function isOnline(status: VaultStatus | null, now: number): boolean {
  return status !== null
    && now - status.updatedAt < STATUS_STALE_MS
    && status.controllerLink === "online"
    && status.state !== "UNKNOWN";
}

export function modeOf(state: DeviceState): VaultMode {
  switch (state) {
    case "UNLOCKED": return "unlocked";
    case "LOCKOUT": return "lockout";
    case "ALARM": return "alarm";
    default: return "locked";
  }
}

const DIRECTIONS: readonly Direction[] = ["CW", "CCW", "IDLE"];

export function parseDial(raw: unknown): VaultDial | null {
  if (!isRecord(raw)) return null;
  const position = intInRange(raw.position, 0, 99);
  const direction = oneOf(raw.direction, DIRECTIONS);
  const updatedAt = timestamp(raw.updatedAt);
  return position === null || direction === null || updatedAt === null ? null : { position, direction, updatedAt };
}

export function toView(status: VaultStatus | null, dial: VaultDial | null, now: number): VaultView {
  if (!status || !isOnline(status, now)) {
    return { mode: "locked", connection: "offline", entry: 0, position: 0, direction: "IDLE" };
  }
  return {
    mode: modeOf(status.state),
    connection: "online",
    entry: status.state === "ENTERING" ? status.entry : 0,
    position: dial?.position ?? 0,
    direction: dial?.direction ?? "IDLE",
  };
}

/* --------------------------------------------------------------- vibration */

export function parseVibration(raw: unknown): VibrationBatch | null {
  if (!isRecord(raw)) return null;
  const threshold = intInRange(raw.threshold, 1, 99);
  const windowMs = intInRange(raw.windowMs, 1, 10_000);
  const periodMs = intInRange(raw.periodMs, 1, 10_000);
  const at = timestamp(raw.at);
  // RTDB may return a short array as an array or as { "0": .., "1": .. }.
  const list = Array.isArray(raw.samples) ? raw.samples : isRecord(raw.samples) ? Object.values(raw.samples) : null;
  if (threshold === null || windowMs === null || periodMs === null || at === null || !list || list.length === 0 || list.length > 8) return null;
  const samples = list.map((value) => intInRange(value, 0, 99));
  if (samples.some((value) => value === null)) return null;
  return { threshold, windowMs, periodMs, samples: samples as number[], at };
}

/** Batch -> timed points; the last sample ends at batch.at. */
export function vibrationPoints(batch: VibrationBatch): VibrationPoint[] {
  const last = batch.samples.length - 1;
  return batch.samples.map((pulses, index) => ({ t: batch.at - (last - index) * batch.periodMs, pulses }));
}

/** Evenly spaced chart series over [end - spanMs, end]. Missing samples are 0
 * (quiet batches are not sent). level = pulses inside the trigger window
 * ending at t, the same rule the STM32 uses. */
export function vibrationSeries(points: VibrationPoint[], config: VibrationConfig, end: number, spanMs: number): VibrationLevel[] {
  const { periodMs, windowMs } = config;
  const perWindow = Math.max(1, Math.round(windowMs / periodMs));
  const slot = (t: number) => Math.round(t / periodMs);
  const bySlot = new Map<number, number>();
  for (const point of points) bySlot.set(slot(point.t), point.pulses);
  const lastSlot = slot(end);
  const count = Math.max(1, Math.round(spanMs / periodMs));
  const series: VibrationLevel[] = [];
  for (let s = lastSlot - count; s <= lastSlot; s++) {
    let level = 0;
    for (let k = 0; k < perWindow; k++) level += bySlot.get(s - k) ?? 0;
    series.push({ t: s * periodMs, level });
  }
  return series;
}

/* ------------------------------------------------------------------ events */

interface EventInfo { type: EventType; severity: Severity; title: string; detail: string }

const EVENT_INFO: Record<string, EventInfo> = {
  BOOT: { type: "connection", severity: "info", title: "Controller started", detail: "STM32 booted; lock driven to LOCK (fail-safe)." },
  ENTRY_START: { type: "authentication", severity: "info", title: "Code entry started", detail: "Local rotary entry in progress." },
  ENTRY_TIMEOUT: { type: "authentication", severity: "info", title: "Code entry timed out", detail: "Partial entry discarded after 10 s idle. Not counted as a failure." },
  UNLOCK_OK: { type: "access", severity: "warning", title: "Vault unlocked", detail: "Correct local code. Lock moved to UNLOCK." },
  AUTH_FAIL: { type: "authentication", severity: "warning", title: "Access denied", detail: "Wrong local code entered." },
  RELOCKED: { type: "access", severity: "info", title: "Vault secured", detail: "Lock moved to LOCK (knob press)." },
  LOCKOUT_START: { type: "authentication", severity: "critical", title: "Access lockout", detail: "3 wrong codes. Knob disabled for 60 s." },
  REMOTE_LOCKOUT: { type: "command", severity: "warning", title: "Remote lockout executed", detail: "Controller confirmed remote lockout (5 min)." },
  LOCKOUT_RESTORED: { type: "authentication", severity: "warning", title: "Lockout restored", detail: "Lockout restored from flash after a reset." },
  LOCKOUT_END: { type: "authentication", severity: "info", title: "Lockout ended", detail: "Knob enabled again." },
  TAMPER: { type: "tamper", severity: "critical", title: "Tamper detected", detail: "Vibration sensor triggered. Alarm active." },
  ALARM_RESTORED: { type: "tamper", severity: "critical", title: "Alarm restored", detail: "Alarm restored from flash after a reset." },
  ALARM_RESET: { type: "tamper", severity: "warning", title: "Alarm cleared by reset", detail: "The controller RESET button was pressed during an alarm. Alarm cleared, vault locked." },
  ALARM_SILENCED: { type: "command", severity: "warning", title: "Alarm sound silenced", detail: "Older firmware event: siren stopped, alarm remained active." },
  ALARM_CLEARED: { type: "tamper", severity: "info", title: "Alarm cleared", detail: "Correct code entered at the vault. Vault remains locked." },
  ENTRY_BLOCKED: { type: "authentication", severity: "critical", title: "Entry blocked", detail: "3 wrong codes during alarm. Knob blocked for 60 s." },
  ENTRY_UNBLOCKED: { type: "authentication", severity: "info", title: "Entry unblocked", detail: "Knob enabled again during alarm." },
  CODE_CHANGED: { type: "command", severity: "warning", title: "Vault code changed", detail: "New code verified and saved in controller flash. The code itself is never shown or stored here." },
  GATEWAY_ONLINE: { type: "connection", severity: "info", title: "Gateway online", detail: "ESP32-S3 connected to the cloud." },
  STM32_LINK_LOST: { type: "connection", severity: "warning", title: "Controller link lost", detail: "ESP32-S3 stopped receiving STM32 status." },
  STM32_LINK_UP: { type: "connection", severity: "info", title: "Controller link restored", detail: "ESP32-S3 receiving STM32 status again." },
};

export function describeEvent(id: string, name: string, atMs: number): SecurityEvent {
  const info = EVENT_INFO[name] ?? { type: "connection", severity: "info", title: "Device event", detail: `Unrecognised event ${name}.` };
  return { id, name, at: new Date(atMs).toISOString(), ...info };
}

export function isGatewayEvent(name: string): boolean {
  return name === "GATEWAY_ONLINE" || name.startsWith("STM32_LINK");
}

/** Firebase map { pushId: { name, at } } -> newest-first list. Invalid entries are skipped. */
export function parseEvents(raw: unknown): SecurityEvent[] {
  if (!isRecord(raw)) return [];
  const events: SecurityEvent[] = [];
  for (const [id, value] of Object.entries(raw)) {
    if (!SAFE_ID.test(id) || !isRecord(value)) continue;
    const at = timestamp(value.at);
    if (typeof value.name !== "string" || !EVENT_NAME.test(value.name) || at === null) continue;
    events.push(describeEvent(id, value.name, at));
  }
  return events.sort((a, b) => Date.parse(b.at) - Date.parse(a.at));
}

/* ---------------------------------------------------------------- commands */

/** Firebase map { pushId: command } -> newest-first list. Unanswered commands
 * past expiry + grace are shown as failed (EXPIRED): never as successful. */
export function parseCommands(raw: unknown, now: number): RemoteCommand[] {
  if (!isRecord(raw)) return [];
  const commands: RemoteCommand[] = [];
  for (const [id, value] of Object.entries(raw)) {
    if (!SAFE_ID.test(id) || !isRecord(value)) continue;
    const kind = oneOf(value.kind, COMMAND_KINDS);
    let status = oneOf(value.status, COMMAND_STATUSES);
    const createdAt = timestamp(value.createdAt);
    const expiresAt = timestamp(value.expiresAt);
    if (kind === null || status === null || createdAt === null || expiresAt === null) continue;
    let reason = typeof value.reason === "string" ? value.reason.slice(0, 32) : "";
    if (isOpen(status) && now > expiresAt + COMMAND_GRACE_MS) {
      status = "failed";
      reason = "EXPIRED";
    }
    commands.push({
      id, kind, status, reason, expiresAt,
      createdAt: new Date(createdAt).toISOString(),
      requestedByEmail: typeof value.requestedByEmail === "string" ? value.requestedByEmail.slice(0, 120) : "",
    });
  }
  return commands.sort((a, b) => Date.parse(b.createdAt) - Date.parse(a.createdAt));
}

export function isOpen(status: CommandStatus): boolean {
  return status === "pending" || status === "acknowledged";
}

export function parseVaultCode(raw: unknown): VaultCode | null {
  if (!Array.isArray(raw) || raw.length !== 3) return null;
  const numbers = raw.map((value) => intInRange(value, 0, 99));
  return numbers.every((value) => value !== null) ? (numbers as VaultCode) : null;
}

export function formatVaultCode(code: VaultCode): string {
  return code.join("-");
}

/** Validates a command request body from the browser. */
export function parseCommandRequest(raw: unknown): CommandRequest | null {
  if (!isRecord(raw)) return null;
  const kind = oneOf(raw.kind, COMMAND_KINDS);
  if (kind === "lockout") return { kind };
  if (kind === "code") {
    const current = parseVaultCode(raw.current);
    const next = parseVaultCode(raw.next);
    return current && next ? { kind, current, next } : null;
  }
  return null;
}
