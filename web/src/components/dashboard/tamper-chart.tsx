"use client";

import { useEffect, useState } from "react";
import { CartesianGrid, Line, LineChart, ReferenceLine, ResponsiveContainer, Tooltip, XAxis, YAxis } from "recharts";
import { useVaultData } from "@/hooks/use-vault-data";
import { isOnline, vibrationSeries } from "@/lib/vault-parse";
import type { VibrationConfig } from "@/types/vault";

const SPAN_MS = 60_000;
const TICK_MS = 1_000;
/* Mirrors vault_config.h until the first batch arrives with the real values. */
const DEFAULT_CONFIG: VibrationConfig = { threshold: 3, windowMs: 500, periodMs: 250 };
const clock = new Intl.DateTimeFormat("en-GB", { timeZone: "Asia/Bangkok", hour: "2-digit", minute: "2-digit", second: "2-digit", hour12: false });

function ChartTooltip({ active, payload, threshold, windowMs }: {
  active?: boolean;
  payload?: readonly { value?: unknown; payload?: unknown }[];
  threshold: number;
  windowMs: number;
}) {
  const point = payload?.[0]?.payload as { t?: number; level?: number } | undefined;
  if (!active || !point || typeof point.t !== "number" || typeof point.level !== "number") return null;
  const over = point.level >= threshold;
  return (
    <div className="border border-white/25 bg-elevated px-3 py-2 text-xs">
      <p className="tabular-nums text-muted">{clock.format(new Date(point.t))} ICT</p>
      <p className="mt-1 tabular-nums">{point.level} pulse{point.level === 1 ? "" : "s"} / {windowMs / 1000} s</p>
      <p className={`mt-1 uppercase ${over ? "text-danger" : "text-muted"}`}>{over ? `≥ trigger (${threshold})` : `below trigger (${threshold})`}</p>
    </div>
  );
}

/** Live KY-002 vibration graph: pulses within the trigger window over the
 * last 60 s, with the trigger level and tamper alarms marked. */
export function TamperChart() {
  const { vibration, events, status, now: dataNow } = useVaultData();
  const [now, setNow] = useState(() => Date.now());

  useEffect(() => {
    const timer = window.setInterval(() => setNow(Date.now()), TICK_MS);
    return () => window.clearInterval(timer);
  }, []);

  const config = vibration.config ?? DEFAULT_CONFIG;
  const lastPoint = vibration.points.at(-1)?.t ?? 0;
  const end = Math.max(now, lastPoint);
  const start = end - SPAN_MS;
  const series = vibrationSeries(vibration.points, config, end, SPAN_MS);
  const peak = series.reduce((max, point) => Math.max(max, point.level), 0);
  const tamperTimes = events
    .filter((event) => (event.name === "TAMPER" || event.name === "ALARM_RESTORED") && Date.parse(event.at) >= start)
    .map((event) => Date.parse(event.at));
  const online = isOnline(status, dataNow);
  const windowS = config.windowMs / 1000;
  const ticks = Array.from({ length: 7 }, (_, index) => end - (6 - index) * 10_000);
  const state = peak >= config.threshold ? "TRIGGER LEVEL REACHED" : peak > 0 ? "Vibration below trigger" : "Quiet";
  const recent = series.filter((point) => point.level > 0).slice(-12).reverse();

  return (
    <section aria-labelledby="tamper-chart-title" className="panel p-5 lg:col-span-12">
      <div className="flex flex-wrap items-start justify-between gap-3">
        <div>
          <h2 id="tamper-chart-title" className="technical-label">Tamper sensor / vibration pulses per {windowS} s</h2>
          <p className="mt-2 max-w-3xl text-xs leading-6 text-muted">
            The KY-002 is an on/off switch: the value is how many pulses it produced within {windowS} s.
            The alarm triggers at <span className="text-foreground">{config.threshold} or more</span>. Live, last 60 s. Quiet periods are not transmitted and show as 0.
          </p>
        </div>
        <dl className="flex gap-6 text-xs">
          <div><dt className="technical-label">Peak / 60 s</dt><dd className="mt-1 text-2xl tabular-nums">{peak}</dd></div>
          <div><dt className="technical-label">Trigger</dt><dd className="mt-1 text-2xl tabular-nums">≥ {config.threshold}</dd></div>
        </dl>
      </div>

      <p className={`mt-3 text-xs uppercase ${peak >= config.threshold ? "text-danger" : "text-muted"}`} aria-live="polite">
        {online ? state : "Device offline / graph paused"}
      </p>

      <div className="mt-3 h-[220px] w-full" role="img"
        aria-label={`Vibration over the last 60 seconds. Peak ${peak} pulses per ${windowS} seconds; trigger at ${config.threshold}. ${tamperTimes.length} tamper alarm(s) in this period.`}>
        <ResponsiveContainer width="100%" height="100%">
          <LineChart data={series} margin={{ top: 18, right: 12, bottom: 4, left: 0 }}>
            <CartesianGrid stroke="rgba(255,255,255,0.08)" vertical={false} />
            <XAxis dataKey="t" type="number" domain={[start, end]} ticks={ticks} allowDataOverflow
              tickFormatter={(t: number) => (end - t < 500 ? "now" : `-${Math.round((end - t) / 1000)}s`)}
              stroke="rgba(255,255,255,0.25)" tick={{ fill: "var(--muted)", fontSize: 11 }} tickLine={false} />
            <YAxis allowDecimals={false} width={32} domain={[0, (dataMax: number) => Math.max(dataMax, config.threshold * 2)]}
              stroke="rgba(255,255,255,0.25)" tick={{ fill: "var(--muted)", fontSize: 11 }} tickLine={false} />
            <ReferenceLine y={config.threshold} stroke="var(--danger)" strokeDasharray="4 4"
              label={{ value: `TRIGGER ≥ ${config.threshold}`, position: "insideTopRight", fill: "var(--danger)", fontSize: 11 }} />
            {tamperTimes.map((t) => (
              <ReferenceLine key={t} x={t} stroke="var(--danger)" strokeWidth={2}
                label={{ value: "TAMPER", position: "insideTopLeft", fill: "var(--danger)", fontSize: 10 }} />
            ))}
            <Tooltip isAnimationActive={false} cursor={{ stroke: "rgba(255,255,255,0.25)" }}
              content={(props) => <ChartTooltip active={props.active} payload={props.payload} threshold={config.threshold} windowMs={config.windowMs} />} />
            <Line type="stepAfter" dataKey="level" stroke="var(--foreground)" strokeWidth={2} dot={false}
              activeDot={{ r: 4, stroke: "var(--surface)", strokeWidth: 2 }} isAnimationActive={false} />
          </LineChart>
        </ResponsiveContainer>
      </div>

      <details className="mt-3 border-t hairline">
        <summary className="cursor-pointer py-3 text-xs uppercase">Data table (recent non-zero values)</summary>
        {recent.length === 0 ? <p className="pb-3 text-xs text-muted">No vibration in the last 60 s.</p> : (
          <table className="mb-3 w-full max-w-md text-left text-xs">
            <thead><tr className="text-muted"><th className="py-1 font-normal">Time (ICT)</th><th className="py-1 font-normal">Pulses / {windowS} s</th><th className="py-1 font-normal">Trigger</th></tr></thead>
            <tbody>
              {recent.map((point) => (
                <tr key={point.t} className="border-t hairline">
                  <td className="py-1 tabular-nums">{clock.format(new Date(point.t))}</td>
                  <td className="py-1 tabular-nums">{point.level}</td>
                  <td className={`py-1 uppercase ${point.level >= config.threshold ? "text-danger" : "text-muted"}`}>{point.level >= config.threshold ? "Reached" : "No"}</td>
                </tr>
              ))}
            </tbody>
          </table>
        )}
      </details>
    </section>
  );
}
