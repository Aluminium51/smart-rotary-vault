/* Data access for the vault: realtime subscriptions (read-only for the
 * browser) and the command request call to the server route. */
import type { User } from "firebase/auth";
import { limitToLast, onValue, orderByChild, query, ref, type Database, type Unsubscribe } from "firebase/database";
import { vaultPaths } from "@/lib/vault-constants";
import type { CommandRequest, CommandRequestResult } from "@/types/vault";

type OnError = (error: Error) => void;

export function subscribeAdminFlag(db: Database, uid: string, onData: (isAdmin: boolean) => void, onError: OnError): Unsubscribe {
  return onValue(ref(db, vaultPaths.admin(uid)), (snapshot) => onData(snapshot.val() === true), onError);
}

export function subscribeStatus(db: Database, onData: (raw: unknown) => void, onError: OnError): Unsubscribe {
  return onValue(ref(db, vaultPaths.status), (snapshot) => onData(snapshot.val()), onError);
}

export function subscribeDial(db: Database, onData: (raw: unknown) => void, onError: OnError): Unsubscribe {
  return onValue(ref(db, vaultPaths.dial), (snapshot) => onData(snapshot.val()), onError);
}

export function subscribeVibration(db: Database, onData: (raw: unknown) => void, onError: OnError): Unsubscribe {
  return onValue(ref(db, vaultPaths.vibration), (snapshot) => onData(snapshot.val()), onError);
}

export function subscribeEvents(db: Database, limit: number, onData: (raw: unknown) => void, onError: OnError): Unsubscribe {
  const events = query(ref(db, vaultPaths.events), orderByChild("at"), limitToLast(limit));
  return onValue(events, (snapshot) => onData(snapshot.val()), onError);
}

export function subscribeCommands(db: Database, limit: number, onData: (raw: unknown) => void, onError: OnError): Unsubscribe {
  const commands = query(ref(db, vaultPaths.commands), orderByChild("createdAt"), limitToLast(limit));
  return onValue(commands, (snapshot) => onData(snapshot.val()), onError);
}

export async function requestCommand(user: User, request: CommandRequest): Promise<CommandRequestResult> {
  try {
    const token = await user.getIdToken();
    const response = await fetch("/api/commands", {
      method: "POST",
      headers: { "Content-Type": "application/json", Authorization: `Bearer ${token}` },
      body: JSON.stringify(request),
    });
    const data: unknown = await response.json().catch(() => null);
    if (response.ok && typeof data === "object" && data !== null && typeof (data as { id?: unknown }).id === "string") {
      return { ok: true, id: (data as { id: string }).id };
    }
    const error = typeof data === "object" && data !== null ? (data as { error?: { code?: unknown; message?: unknown } }).error : undefined;
    return {
      ok: false,
      code: typeof error?.code === "string" ? error.code : `HTTP_${response.status}`,
      message: typeof error?.message === "string" ? error.message : "Command request failed.",
    };
  } catch {
    return { ok: false, code: "NETWORK", message: "Network error. Command not sent." };
  }
}
