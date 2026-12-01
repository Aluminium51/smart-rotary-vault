"use client";

import { useState } from "react";
import Link from "next/link";
import dynamic from "next/dynamic";
import { ArrowUpRight, Radio, ShieldAlert, ShieldCheck, WifiOff } from "lucide-react";
import { Button } from "@/components/ui/button";
import { Dialog, DialogContent, DialogDescription, DialogHeader, DialogTitle } from "@/components/ui/dialog";
import { EventRows } from "@/components/dashboard/event-rows";
import { TamperChart } from "@/components/dashboard/tamper-chart";
import { useAuth } from "@/hooks/use-auth";
import { useVaultData } from "@/hooks/use-vault-data";
import { MAX_FAILED_ATTEMPTS } from "@/lib/vault-constants";
import { isOnline, isOpen, toView } from "@/lib/vault-parse";
import { requestCommand } from "@/services/vault-service";
import type { CommandKind, CommandStatus, DeviceState, VaultStatus } from "@/types/vault";

const stateColor: Record<DeviceState, string> = {
  UNKNOWN: "text-offline", LOCKED: "text-success", ENTERING: "text-success", UNLOCKED: "text-warning", ALARM: "text-danger", LOCKOUT: "text-danger",
};
const commandColor: Record<CommandStatus, string> = {
  pending: "text-warning", acknowledged: "text-warning", executed: "text-success", rejected: "text-danger", failed: "text-danger",
};
const commandLabel: Record<CommandStatus, string> = {
  pending: "COMMAND PENDING", acknowledged: "SENT TO DEVICE", executed: "EXECUTED", rejected: "REJECTED", failed: "FAILED",
};
const kindLabel: Record<CommandKind, string> = { lockout: "Remote lockout", silence: "Alarm silence", code: "Code change" };
const dateTime = new Intl.DateTimeFormat("en-GB", { timeZone: "Asia/Bangkok", dateStyle: "medium", timeStyle: "medium" });
const VaultViewer = dynamic(() => import("@/components/vault-3d/vault-viewer"), { ssr: false, loading: () => <div role="status" className="flex h-[280px] items-center justify-center text-xs text-muted">Loading 3D viewer…</div> });

function advisoryFor(status: VaultStatus | null, online: boolean): string {
  if (!status) return "No status received yet. Check that the ESP32 gateway is powered and connected to Wi-Fi.";
  if (!online) {
    return status.controllerLink === "offline"
      ? "Gateway online but the vault controller is not responding. Displayed state may be stale."
      : "Device offline. Displayed state may be stale.";
  }
  switch (status.state) {
    case "ALARM": return status.silenced
      ? "Tamper alarm active, siren silenced. Enter the code at the vault to clear it."
      : "Tamper alarm active. Inspect the vault locally.";
    case "LOCKOUT": return `Access locked out. Knob disabled for ${status.remainingS} s.`;
    case "UNLOCKED": return "Vault unlocked locally. It relocks on knob press or after 15 s.";
    case "ENTERING": return `Local code entry in progress (${status.entry} of 3 numbers).`;
    default: return status.failed > 0 ? `${status.failed} failed attempt(s) since last success.` : "No active security warnings.";
  }
}

export function Dashboard() {
  const { auth } = useAuth();
  const { status, dial, events, commands, now, loading, error } = useVaultData();
  const [confirm, setConfirm] = useState<"lockout" | "silence" | null>(null);
  const [sending, setSending] = useState(false);
  const [requestError, setRequestError] = useState<string | null>(null);

  const online = isOnline(status, now);
  const view = toView(status, dial, now);
  const state: DeviceState = online && status ? status.state : "UNKNOWN";
  const alarm = online && status?.state === "ALARM";
  const advisory = advisoryFor(status, online);
  const [latestCommand, ...olderCommands] = commands;
  const commandOpen = commands.some((command) => isOpen(command.status));
  const lockoutAllowed = online && (state === "LOCKED" || state === "ENTERING" || state === "UNLOCKED");
  const silenceAllowed = alarm && !status?.silenced;
  const recentEvents = events.slice(0, 5);

  async function sendCommand() {
    if (!confirm || auth.status !== "admin") return;
    const kind = confirm;
    setConfirm(null);
    setSending(true);
    setRequestError(null);
    const result = await requestCommand(auth.user, { kind });
    if (!result.ok) setRequestError(result.message);
    setSending(false);
  }

  return (
    <>
      <div className="mb-5 flex flex-wrap items-end justify-between gap-5 border-b hairline pb-4">
        <div>
          <p className="technical-label mb-3">01 / Operations</p>
          <h1 className="text-3xl font-medium tracking-[-.05em] sm:text-4xl">Security control center</h1>
          <p className="mt-3 text-sm text-muted">Vault 01 <span className="mx-2">/</span> Live telemetry via Firebase</p>
        </div>
      </div>

      {error && <p role="alert" className="mb-4 border-l-2 border-danger pl-3 text-sm text-danger">{error}</p>}

      {alarm && <div role="alert" aria-atomic="true" className="mb-4 flex items-start gap-3 border border-danger bg-surface p-4 sm:p-5">
        <ShieldAlert size={24} className="shrink-0 text-danger" aria-hidden="true" />
        <div className="min-w-0">
          <div className="flex flex-wrap items-center gap-x-4 gap-y-1">
            <h2 className="text-base font-medium uppercase tracking-[.06em] text-danger">Tamper detected</h2>
            <span className="text-[.65rem] uppercase tracking-[.1em] text-muted">Critical / {status?.silenced ? "Siren silenced" : "Siren active"}</span>
          </div>
          <p className="mt-2 text-xs leading-6">Impact sensor triggered. Inspect the vault locally. Silencing stops the siren only; the alarm stays active until the code is entered at the vault.</p>
        </div>
      </div>}

      <div className="grid gap-4 lg:grid-cols-12">
        <div className="min-w-0 space-y-4 lg:col-span-7">
          <section aria-labelledby="vault-status" className="panel min-w-0 p-5">
            <div className="flex items-start justify-between gap-4">
              <h2 id="vault-status" className="technical-label">Vault status / device confirmed</h2>
              {online && state === "LOCKED"
                ? <ShieldCheck size={20} className="text-success" aria-hidden="true" />
                : <ShieldAlert size={20} className="text-warning" aria-hidden="true" />}
            </div>
            <div className={`mt-4 break-words text-[clamp(3rem,7vw,5.5rem)] leading-none tracking-[-.08em] ${online ? stateColor[state] : "text-offline"}`}>
              {loading ? "SYNCING" : online ? state : "OFFLINE"}
            </div>
            <div className="mt-4 grid gap-4 border-t hairline pt-4 sm:grid-cols-2">
              <div>
                <p className="technical-label">Device link</p>
                <p className={`mt-2 flex items-center gap-2 text-sm uppercase ${online ? "text-success" : "text-muted"}`}>
                  {online ? <Radio size={15} aria-hidden="true" /> : <WifiOff size={15} aria-hidden="true" />}
                  {online ? "Online" : status?.controllerLink === "offline" ? "Controller offline" : "Offline"}
                </p>
              </div>
              <div>
                <p className="technical-label">Last sync</p>
                {status ? <time dateTime={new Date(status.updatedAt).toISOString()} className="mt-2 block text-sm tabular-nums">
                  {dateTime.format(new Date(status.updatedAt))} ICT
                </time> : <p className="mt-2 text-sm text-muted">Never</p>}
              </div>
            </div>
            <p className={`mt-4 border-l-2 pl-3 text-xs leading-5 text-muted ${alarm || state === "LOCKOUT" ? "border-danger" : "border-warning"}`}>{advisory}</p>
          </section>

          <section aria-labelledby="security-title" className="panel p-5">
            <h2 id="security-title" className="technical-label">Security monitoring</h2>
            <div className="mt-4 grid grid-cols-2 gap-4 border-b hairline pb-4">
              <div>
                <p className="technical-label">Failed attempts / {MAX_FAILED_ATTEMPTS} max</p>
                <p className={`mt-3 text-4xl tabular-nums ${online && (status?.failed ?? 0) > 0 ? "text-warning" : ""}`}>
                  {online && status ? String(status.failed).padStart(2, "0") : "--"}
                </p>
              </div>
              <div>
                <p className="technical-label">Tamper sensor</p>
                <p className={`mt-4 text-sm uppercase ${alarm ? "text-danger" : online ? "text-success" : "text-muted"}`}>
                  {!online ? "Unknown" : alarm ? (status?.silenced ? "ALARM / SILENCED" : "TAMPER DETECTED") : "Normal"}
                </p>
              </div>
            </div>
            <div className="mt-5 grid grid-cols-2 gap-4">
              <div>
                <p className="technical-label">Lockout remaining</p>
                <p className="mt-2 text-sm tabular-nums">{online && status && status.remainingS > 0 ? `${status.remainingS} s` : "—"}</p>
              </div>
              <div>
                <p className="technical-label">Gateway Wi-Fi</p>
                <p className="mt-2 text-sm tabular-nums">{status?.rssi != null ? `${status.rssi} dBm` : "—"}</p>
              </div>
            </div>
          </section>
        </div>

        <section aria-label="3D vault, live dial and code entry progress" className="panel flex min-w-0 flex-col p-5 pb-3 lg:col-span-5">
          <VaultViewer telemetry={view} />
        </section>

        <TamperChart />

        <section aria-labelledby="remote-title" className="panel p-5 lg:col-span-12">
          <div className="flex flex-wrap items-start justify-between gap-3">
            <div>
              <h2 id="remote-title" className="technical-label">Remote operations</h2>
              <p className="mt-2 text-xs text-muted">Requests only. The vault controller decides and confirms. There is no remote unlock.</p>
            </div>
            <span className="border border-white/25 px-2 py-1 text-[.65rem] uppercase text-muted">Firebase channel</span>
          </div>
          <div className="mt-4 flex flex-wrap gap-3">
            <Button variant="outline" className="h-11 border-white/25 bg-elevated px-4 text-xs hover:bg-white/10"
              disabled={!lockoutAllowed || commandOpen || sending} onClick={() => setConfirm("lockout")}>
              Request lockout
            </Button>
            <Button variant="outline" className="h-11 border-white/25 bg-elevated px-4 text-xs hover:bg-white/10"
              disabled={!silenceAllowed || commandOpen || sending} onClick={() => setConfirm("silence")}>
              Silence alarm
            </Button>
          </div>
          <p className="mt-3 text-xs text-muted">
            {!online ? "Commands unavailable while the device is offline."
              : commandOpen || sending ? "Waiting for the device to answer the current command."
                : alarm ? (status?.silenced ? "Siren already silenced. Clear the alarm with the code at the vault." : "Silence stops the siren; it does not clear the alarm.")
                  : state === "LOCKOUT" ? "Vault already locked out." : "Alarm silence is available only during an active alarm."}
          </p>
          {requestError && <p role="alert" className="mt-3 border-l-2 border-danger pl-3 text-xs text-danger">{requestError}</p>}
          <div aria-live="polite" aria-atomic="true" className="mt-4 border-t hairline pt-4">
            <p className="technical-label mb-3">Latest command</p>
            {latestCommand ? <>
              <div className="flex flex-wrap items-center justify-between gap-2 text-sm">
                <span className="uppercase">{kindLabel[latestCommand.kind]}</span>
                <strong className={commandColor[latestCommand.status]}>
                  {commandLabel[latestCommand.status]}{latestCommand.reason && latestCommand.reason !== "OK" ? ` / ${latestCommand.reason}` : ""}
                </strong>
              </div>
              <p className="mt-2 break-all text-xs text-muted">{latestCommand.id}</p>
              <p className="mt-2 text-xs text-muted">Requested <time dateTime={latestCommand.createdAt}>{dateTime.format(new Date(latestCommand.createdAt))} ICT</time>{latestCommand.requestedByEmail && ` by ${latestCommand.requestedByEmail}`}</p>
            </> : <p className="text-xs text-muted">No commands recorded.</p>}
          </div>
          {olderCommands.length > 0 && <details className="mt-4 border-t hairline">
            <summary className="cursor-pointer py-3 text-xs uppercase">Command audit trail ({olderCommands.length})</summary>
            <div role="region" aria-label="Older commands" tabIndex={0} className="max-h-48 divide-y divide-white/12 overflow-y-auto overscroll-contain">
              {olderCommands.map((command) => <div key={command.id} className="grid min-w-0 gap-2 py-3 text-xs sm:grid-cols-[minmax(0,1fr)_auto]">
                <div className="min-w-0">
                  <p className="uppercase">{kindLabel[command.kind]}</p>
                  <p className="mt-1 break-all text-muted">{command.id}</p>
                  <p className="mt-1 text-muted">Requested <time dateTime={command.createdAt}>{dateTime.format(new Date(command.createdAt))} ICT</time>{command.requestedByEmail && ` by ${command.requestedByEmail}`}</p>
                </div>
                <span className={commandColor[command.status]}>{commandLabel[command.status]}{command.reason && command.reason !== "OK" ? ` / ${command.reason}` : ""}</span>
              </div>)}
            </div>
          </details>}
        </section>

        <section aria-labelledby="events-title" className="panel p-5 sm:p-7 lg:col-span-12">
          <div className="flex flex-wrap items-center justify-between gap-3">
            <h2 id="events-title" className="technical-label">Recent security events</h2>
            <Link href="/logs" className="flex items-center gap-1 text-xs uppercase hover:underline">
              Full history <ArrowUpRight size={14} aria-hidden="true" />
            </Link>
          </div>
          <div className="mt-4">{loading ? <p className="border-t hairline py-10 text-sm text-muted">Loading events…</p> : <EventRows events={recentEvents} />}</div>
        </section>
      </div>

      <Dialog open={confirm !== null} onOpenChange={(open) => { if (!open) setConfirm(null); }}>
        <DialogContent className="max-w-md gap-5 bg-surface p-6" showCloseButton={false}>
          <DialogHeader>
            <DialogTitle className="text-base uppercase">Confirm {confirm === "lockout" ? "remote lockout" : "alarm silence"}</DialogTitle>
            <DialogDescription className="mt-2 leading-6">
              {confirm === "lockout"
                ? "The vault will lock (if open) and ignore the knob for 5 minutes. This is recorded with your account."
                : "The siren will stop. The alarm stays active until the code is entered at the vault. This is recorded with your account."}
              {" "}The result is shown only after the vault confirms it.
            </DialogDescription>
          </DialogHeader>
          <div className="flex justify-end gap-2">
            <Button variant="outline" className="h-10 border-white/25 bg-elevated px-4" onClick={() => setConfirm(null)}>Cancel</Button>
            <Button className="h-10 px-4" onClick={() => void sendCommand()}>Send command</Button>
          </div>
        </DialogContent>
      </Dialog>
    </>
  );
}
