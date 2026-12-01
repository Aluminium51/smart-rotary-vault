"use client";

import { useState, type FormEvent } from "react";
import { KeyRound } from "lucide-react";
import { Button } from "@/components/ui/button";
import { Dialog, DialogContent, DialogDescription, DialogHeader, DialogTitle } from "@/components/ui/dialog";
import { useAuth } from "@/hooks/use-auth";
import { useVaultData } from "@/hooks/use-vault-data";
import { CODE_LENGTH, MAX_FAILED_ATTEMPTS } from "@/lib/vault-constants";
import { isOnline, isOpen, parseVaultCode } from "@/lib/vault-parse";
import { requestCommand } from "@/services/vault-service";
import type { CommandStatus, VaultCode } from "@/types/vault";

type Fields = [string, string, string];
const empty = (): Fields => ["", "", ""];

const statusLabel: Record<CommandStatus, string> = {
  pending: "COMMAND PENDING", acknowledged: "SENT TO DEVICE", executed: "CODE CHANGED", rejected: "REJECTED", failed: "FAILED",
};
const statusColor: Record<CommandStatus, string> = {
  pending: "text-warning", acknowledged: "text-warning", executed: "text-success", rejected: "text-danger", failed: "text-danger",
};
const reasonText: Record<string, string> = {
  WRONG_CODE: "Current code was wrong. This counted as a failed attempt.",
  NOT_LOCKED: "The vault was not LOCKED.",
  STORE_FAILED: "The controller could not save the code. The old code is still active.",
  EXPIRED: "The device did not answer in time. The old code is still active.",
  NO_ACK: "The controller did not answer. Check the vault status before retrying.",
  DEVICE_OFFLINE: "The controller was offline. The old code is still active.",
  NO_PAYLOAD: "The request data was missing. The old code is still active.",
};

function toCode(fields: Fields): VaultCode | null {
  if (!fields.every((field) => /^\d{1,2}$/.test(field))) return null;
  return parseVaultCode(fields.map(Number));
}

function CodeInputs({ legend, name, values, onChange }: { legend: string; name: string; values: Fields; onChange: (values: Fields) => void }) {
  return (
    <fieldset className="min-w-0">
      <legend className="technical-label mb-2">{legend}</legend>
      <div className="flex gap-2">
        {values.map((value, index) => (
          <input key={index} id={`${name}-${index}`} type="password" inputMode="numeric" autoComplete="off" maxLength={2}
            aria-label={`${legend}, number ${index + 1} of ${CODE_LENGTH}`} className="field w-16 text-center tabular-nums"
            value={value} placeholder="00"
            onChange={(event) => {
              const next = [...values] as Fields;
              next[index] = event.target.value.replace(/\D/g, "").slice(0, 2);
              onChange(next);
            }} />
        ))}
      </div>
    </fieldset>
  );
}

/** Change the vault code from the web. The STM32 checks the current code;
 * the codes are never stored where a browser can read them. */
export function CodeChangeForm() {
  const { auth } = useAuth();
  const { status, commands, now } = useVaultData();
  const [current, setCurrent] = useState<Fields>(empty);
  const [next, setNext] = useState<Fields>(empty);
  const [repeat, setRepeat] = useState<Fields>(empty);
  const [formError, setFormError] = useState<string | null>(null);
  const [pending, setPending] = useState<{ current: VaultCode; next: VaultCode } | null>(null);
  const [sending, setSending] = useState(false);

  const online = isOnline(status, now);
  const locked = online && status?.state === "LOCKED";
  const commandOpen = commands.some((command) => isOpen(command.status));
  const latest = commands.find((command) => command.kind === "code");
  const disabled = !locked || commandOpen || sending;

  function review(event: FormEvent<HTMLFormElement>) {
    event.preventDefault();
    setFormError(null);
    const currentCode = toCode(current);
    const nextCode = toCode(next);
    const repeatCode = toCode(repeat);
    if (!currentCode || !nextCode || !repeatCode) {
      setFormError("Each code needs 3 numbers from 0 to 99.");
      return;
    }
    if (nextCode.join("-") !== repeatCode.join("-")) {
      setFormError("The new code and its confirmation do not match.");
      return;
    }
    setPending({ current: currentCode, next: nextCode });
  }

  async function send() {
    if (!pending || auth.status !== "admin") return;
    const request = { kind: "code" as const, current: pending.current, next: pending.next };
    setPending(null);
    setCurrent(empty());
    setNext(empty());
    setRepeat(empty());
    setSending(true);
    const result = await requestCommand(auth.user, request);
    if (!result.ok) setFormError(result.message);
    setSending(false);
  }

  return (
    <section aria-labelledby="code-title" className="panel mt-4 p-5 sm:p-7">
      <div className="flex flex-wrap items-start justify-between gap-3">
        <div>
          <h2 id="code-title" className="technical-label flex items-center gap-2"><KeyRound size={14} aria-hidden="true" /> Vault code</h2>
          <p className="mt-2 max-w-2xl text-xs leading-6 text-muted">
            Set a new {CODE_LENGTH}-number code (each 0–99, counted in knob clicks). The vault checks the current code first and saves the new one in its flash memory, so it survives power loss.
            A wrong current code counts as a failed attempt ({MAX_FAILED_ATTEMPTS} → lockout).
          </p>
        </div>
        <span className={`text-[.68rem] uppercase ${locked ? "text-success" : "text-muted"}`}>{locked ? "Available" : "Requires LOCKED + online"}</span>
      </div>

      <form onSubmit={review} className="mt-5 grid gap-5 md:grid-cols-3">
        <CodeInputs legend="Current code" name="code-current" values={current} onChange={setCurrent} />
        <CodeInputs legend="New code" name="code-new" values={next} onChange={setNext} />
        <CodeInputs legend="Repeat new code" name="code-repeat" values={repeat} onChange={setRepeat} />
        <div className="md:col-span-3">
          {formError && <p role="alert" className="mb-3 border-l-2 border-danger pl-3 text-xs text-danger">{formError}</p>}
          <Button type="submit" disabled={disabled} className="h-11 px-4 text-xs">Change code</Button>
          <p className="mt-3 text-xs text-muted">
            {!online ? "Unavailable while the device is offline."
              : !locked ? "Lock the vault first (it must show LOCKED)."
                : commandOpen || sending ? "Waiting for the device to answer the current command." : "The codes are sent only to the vault and are never shown or stored in the dashboard."}
          </p>
        </div>
      </form>

      <div aria-live="polite" aria-atomic="true" className="mt-5 border-t hairline pt-4 text-xs">
        <p className="technical-label mb-2">Last code change</p>
        {latest ? <>
          <p className={`uppercase ${statusColor[latest.status]}`}>{statusLabel[latest.status]}{latest.reason && latest.reason !== "OK" ? ` / ${latest.reason}` : ""}</p>
          {reasonText[latest.reason] && <p className="mt-1 text-muted">{reasonText[latest.reason]}</p>}
          <p className="mt-1 break-all text-muted">{latest.id}{latest.requestedByEmail && ` / ${latest.requestedByEmail}`}</p>
        </> : <p className="text-muted">None recorded.</p>}
      </div>

      <Dialog open={pending !== null} onOpenChange={(open) => { if (!open) setPending(null); }}>
        <DialogContent className="max-w-md gap-5 bg-surface p-6" showCloseButton={false}>
          <DialogHeader>
            <DialogTitle className="text-base uppercase">Confirm code change</DialogTitle>
            <DialogDescription className="mt-2 leading-6">
              The vault will accept the new code only if the current code is correct. Make sure you remember the new code: it cannot be read back from the dashboard.
              This change is recorded with your account.
            </DialogDescription>
          </DialogHeader>
          <div className="flex justify-end gap-2">
            <Button variant="outline" className="h-10 border-white/25 bg-elevated px-4" onClick={() => setPending(null)}>Cancel</Button>
            <Button className="h-10 px-4" onClick={() => void send()}>Change code</Button>
          </div>
        </DialogContent>
      </Dialog>
    </section>
  );
}
