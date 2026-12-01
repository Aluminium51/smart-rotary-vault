import { CODE_LENGTH } from "@/lib/vault-constants";
import type { VaultView } from "@/types/vault";

/** 2D dial: live number + direction (owner decision 2026-12-01) and code-entry progress. */
export function RotaryDial({ position, direction, entry, connection }: Pick<VaultView, "position" | "direction" | "entry" | "connection">) {
  const online = connection === "online";
  const segments = Array.from({ length: CODE_LENGTH }, (_, index) => index < entry);
  return (
    <div className="flex flex-col items-center justify-center gap-5 py-4">
      <div className="relative aspect-square w-[min(100%,260px)]" role="img" aria-label={online ? `Dial ${position}, ${direction === "IDLE" ? "stationary" : direction}, code entry ${entry} of ${CODE_LENGTH}` : "Dial unavailable, device offline"}>
        <div className="dial-track absolute inset-0 rounded-full border border-white/25" />
        <div className="dial-core absolute inset-[12%] rounded-full border border-white/30" />
        <div className="dial-pointer absolute inset-[7%] transition-transform duration-200 motion-reduce:transition-none" style={{ transform: `rotate(${position * 3.6}deg)` }}>
          <div className="absolute left-1/2 top-0 h-7 w-[2px] -translate-x-1/2 bg-white" />
        </div>
        <div className="absolute inset-[22%] flex flex-col items-center justify-center rounded-full border border-white/15 bg-elevated text-center">
          <span className="technical-label">Dial</span>
          <span className="text-[clamp(2.5rem,7vw,4.25rem)] leading-none tabular-nums">{online ? String(position).padStart(2, "0") : "--"}</span>
          <span className="mt-2 text-xs text-muted">/ 100</span>
        </div>
      </div>
      <div className="flex w-full max-w-[260px] flex-col gap-2 border-t hairline pt-3 text-xs uppercase">
        <div className="flex justify-between"><span className="text-muted">Rotation</span><span>{!online ? "—" : direction === "IDLE" ? "Stationary" : direction}</span></div>
        <div className="flex items-center justify-between">
          <span className="text-muted">Code entry {online ? entry : "—"} / {CODE_LENGTH}</span>
          <span className="flex gap-1" aria-hidden="true">
            {segments.map((done, index) => <span key={index} className={`h-2 w-6 border border-white/40 ${done ? "bg-white" : ""}`} />)}
          </span>
        </div>
      </div>
    </div>
  );
}
