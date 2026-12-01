"use client";

import { CodeChangeForm } from "@/components/settings/code-change-form";
import { useVaultData } from "@/hooks/use-vault-data";
import { STATUS_STALE_MS, VAULT_ID } from "@/lib/vault-constants";
import { isOnline } from "@/lib/vault-parse";

const dateTime = new Intl.DateTimeFormat("en-GB", { timeZone: "Asia/Bangkok", dateStyle: "medium", timeStyle: "medium" });

export default function SettingsPage() {
  const { status, now } = useVaultData();
  const online = isOnline(status, now);
  const details = [
    ["Device identifier", VAULT_ID],
    ["Connection path", "STM32 / UART / ESP32-S3 / Wi-Fi / Firebase RTDB"],
    ["Device link", online ? "ONLINE" : "OFFLINE"],
    ["Controller (STM32) link", status ? (status.controllerLink === "online" ? "UP" : "DOWN") : "Unknown"],
    ["Gateway Wi-Fi signal", status?.rssi != null ? `${status.rssi} dBm` : "Unknown"],
    ["Last synchronization", status ? `${dateTime.format(new Date(status.updatedAt))} ICT` : "Never"],
    ["Offline after", `${STATUS_STALE_MS / 1000} s without a gateway update`],
    ["Firmware", "STM32: Version_1 (Vault_V1) / ESP32-S3: Version_2 (vault_cloud)"],
  ];
  return (
    <>
      <div className="mb-8 border-b hairline pb-6">
        <p className="technical-label mb-3">03 / Inventory</p>
        <h1 className="text-3xl font-medium tracking-[-.05em] sm:text-4xl">Device information</h1>
        <p className="mt-3 text-sm text-muted">Read-only / reported by the ESP32-S3 gateway</p>
      </div>
      <section aria-labelledby="identity-title" className="panel p-5 sm:p-7">
        <div className="flex flex-wrap justify-between gap-3">
          <h2 id="identity-title" className="technical-label">Vault 01 / Device profile</h2>
          <span className={`text-[.68rem] uppercase ${online ? "text-success" : "text-muted"}`}>{online ? "Live" : "Offline"}</span>
        </div>
        <dl className="mt-5 grid gap-x-8 lg:grid-cols-2">
          {details.map(([label, value]) => (
            <div key={label} className="grid gap-2 border-t hairline py-4 sm:grid-cols-[180px_minmax(0,1fr)] lg:grid-cols-1 xl:grid-cols-[180px_minmax(0,1fr)]">
              <dt className="technical-label">{label}</dt>
              <dd className="min-w-0 break-words text-sm">{value}</dd>
            </div>
          ))}
        </dl>
      </section>
      <CodeChangeForm />
      <p className="mt-5 max-w-3xl text-xs leading-6 text-muted">
        Physical security decisions remain on the STM32. The web console can request a lockout, an alarm silence or a code change (current code required); it can never unlock the vault.
      </p>
    </>
  );
}
