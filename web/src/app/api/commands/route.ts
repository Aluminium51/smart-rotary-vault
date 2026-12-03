/* POST /api/commands — the only way to create a remote command.
 * 1. Verify the Firebase ID token and that the user is listed in /admins.
 * 2. Validate the request (lockout | code; there is no unlock or silence).
 * 3. Refuse when the vault is offline or another command is still open.
 * 4. Record a uniquely identified, expiring command for the ESP32 to pick up.
 *    For "code", the current/new codes go ONLY to deviceSecrets/<vault>/<id>,
 *    which administrators cannot read; the gateway deletes it after delivery.
 *    The STM32 checks the current code before saving the new one.
 * The result (executed / rejected) is written later by the device. */
import { ServerValue } from "firebase-admin/database";
import { AdminConfigError, getAdmin } from "@/lib/firebase-admin";
import { COMMAND_GRACE_MS, COMMAND_TTL_MS, vaultPaths } from "@/lib/vault-constants";
import { formatVaultCode, isOnline, parseCommandRequest, parseStatus } from "@/lib/vault-parse";

function fail(status: number, code: string, message: string) {
  return Response.json({ error: { code, message } }, { status });
}

export async function POST(request: Request) {
  const match = /^Bearer\s+(\S+)$/.exec(request.headers.get("authorization") ?? "");
  if (!match) return fail(401, "UNAUTHENTICATED", "Sign in again.");

  let admin: ReturnType<typeof getAdmin>;
  try {
    admin = getAdmin();
  } catch (error) {
    if (error instanceof AdminConfigError) console.error(`[api/commands] ${error.message}`);
    else console.error("[api/commands] admin init failed", error);
    return fail(500, "SERVER_NOT_CONFIGURED", "Server Firebase credentials are not configured.");
  }

  let uid: string;
  let email: string;
  try {
    const decoded = await admin.auth.verifyIdToken(match[1], true);
    uid = decoded.uid;
    email = decoded.email ?? "";
  } catch {
    return fail(401, "UNAUTHENTICATED", "Session expired. Sign in again.");
  }

  const isAdmin = (await admin.db.ref(vaultPaths.admin(uid)).get()).val() === true;
  if (!isAdmin) return fail(403, "FORBIDDEN", "This account is not an administrator.");

  let body: unknown;
  try {
    body = await request.json();
  } catch {
    return fail(400, "BAD_REQUEST", "Invalid JSON body.");
  }
  const command = parseCommandRequest(body);
  if (!command) return fail(400, "BAD_REQUEST", "Unknown command or invalid code (3 numbers, 0-99).");
  const { kind } = command;

  const now = Date.now();
  const status = parseStatus((await admin.db.ref(vaultPaths.status).get()).val());
  if (!isOnline(status, now)) return fail(409, "DEVICE_OFFLINE", "Vault is offline. Command not sent.");
  if (kind === "code" && status?.state !== "LOCKED") {
    return fail(409, "VAULT_NOT_LOCKED", "The code can only be changed while the vault is LOCKED.");
  }

  // One command at a time. Close out abandoned ones so they never execute.
  const commandsRef = admin.db.ref(vaultPaths.commands);
  let busy = false;
  const cleanup: string[] = [];
  for (const openStatus of ["pending", "acknowledged"]) {
    const open = await commandsRef.orderByChild("status").equalTo(openStatus).get();
    const updates: Record<string, unknown> = {};
    open.forEach((child) => {
      const expiresAt = Number(child.child("expiresAt").val());
      if (Number.isFinite(expiresAt) && now > expiresAt + COMMAND_GRACE_MS) {
        updates[`${child.key}/status`] = "failed";
        updates[`${child.key}/reason`] = "EXPIRED";
        updates[`${child.key}/updatedAt`] = ServerValue.TIMESTAMP;
        if (child.key) cleanup.push(child.key);
      } else {
        busy = true;
      }
    });
    if (Object.keys(updates).length > 0) await commandsRef.update(updates);
  }
  // Codes must never stay behind: remove secrets of expired commands, including
  // any the gateway could not delete.
  const secrets = await admin.db.ref(vaultPaths.secrets).get();
  secrets.forEach((child) => {
    const expiresAt = Number(child.child("expiresAt").val());
    if (child.key && (!Number.isFinite(expiresAt) || now > expiresAt + COMMAND_GRACE_MS)) cleanup.push(child.key);
  });
  await Promise.all([...new Set(cleanup)].map((id) => admin.db.ref(vaultPaths.secret(id)).remove()));
  if (busy) return fail(409, "COMMAND_IN_PROGRESS", "Another command is still waiting for the device.");

  const id = commandsRef.push().key;
  if (!id) return fail(500, "INTERNAL", "Could not create a command ID.");
  const expiresAt = now + COMMAND_TTL_MS;
  // One atomic write: the public command record (never contains codes) and,
  // for a code change, the device-only secret.
  const writes: Record<string, unknown> = {
    [`${vaultPaths.commands}/${id}`]: {
      kind,
      status: "pending",
      reason: "",
      createdAt: ServerValue.TIMESTAMP,
      expiresAt,
      requestedBy: uid,
      requestedByEmail: email,
      updatedAt: ServerValue.TIMESTAMP,
    },
  };
  if (command.kind === "code") {
    writes[vaultPaths.secret(id)] = {
      current: formatVaultCode(command.current),
      next: formatVaultCode(command.next),
      expiresAt,
    };
  }
  await admin.db.ref().update(writes);
  console.info(`[api/commands] ${kind} ${id} requested by ${uid}`);  // never log codes
  return Response.json({ id }, { status: 202 });
}
