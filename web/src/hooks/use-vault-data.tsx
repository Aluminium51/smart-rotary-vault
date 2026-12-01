"use client";

import { createContext, useContext, useEffect, useState } from "react";
import { getFirebase } from "@/lib/firebase";
import { parseCommands, parseDial, parseEvents, parseStatus, parseVibration, vibrationPoints } from "@/lib/vault-parse";
import { subscribeCommands, subscribeDial, subscribeEvents, subscribeStatus, subscribeVibration } from "@/services/vault-service";
import type { RemoteCommand, SecurityEvent, VaultDial, VaultStatus, VibrationConfig, VibrationPoint } from "@/types/vault";

const EVENT_LIMIT = 300;
const COMMAND_LIMIT = 20;
const CLOCK_TICK_MS = 5_000;
/** Vibration points kept in memory (the graph is live; history is not stored in the database). */
const VIBRATION_KEEP_MS = 5 * 60_000;

interface VaultData {
  /** null = no valid status received yet. */
  status: VaultStatus | null;
  /** Live dial (number + direction), latest value. */
  dial: VaultDial | null;
  /** Live vibration samples received since the page opened. */
  vibration: { config: VibrationConfig | null; points: VibrationPoint[] };
  events: SecurityEvent[];
  commands: RemoteCommand[];
  loading: boolean;
  error: string | null;
  /** Ticks every 5 s so staleness and command expiry update without new data. */
  now: number;
}

const VaultDataContext = createContext<VaultData | null>(null);

/** One set of realtime listeners for the whole console. Mount only for admins. */
export function VaultDataProvider({ children }: Readonly<{ children: React.ReactNode }>) {
  const [status, setStatus] = useState<VaultStatus | null>(null);
  const [dial, setDial] = useState<VaultDial | null>(null);
  const [vibration, setVibration] = useState<{ config: VibrationConfig | null; points: VibrationPoint[] }>({ config: null, points: [] });
  const [events, setEvents] = useState<SecurityEvent[]>([]);
  const [rawCommands, setRawCommands] = useState<unknown>(null);
  const [loaded, setLoaded] = useState({ status: false, events: false, commands: false });
  const [error, setError] = useState<string | null>(null);
  const [now, setNow] = useState(() => Date.now());

  useEffect(() => {
    const { db } = getFirebase();
    const onError = (cause: Error) => setError(`Realtime data unavailable: ${cause.message}`);
    const stops = [
      subscribeStatus(db, (raw) => { setStatus(parseStatus(raw)); setLoaded((l) => ({ ...l, status: true })); }, onError),
      subscribeDial(db, (raw) => setDial(parseDial(raw)), onError),
      subscribeVibration(db, (raw) => {
        const batch = parseVibration(raw);
        if (!batch) return;
        setVibration((previous) => {
          const incoming = vibrationPoints(batch);
          const keepAfter = batch.at - VIBRATION_KEEP_MS;
          const merged = [...previous.points.filter((p) => p.t > keepAfter && !incoming.some((n) => n.t === p.t)), ...incoming]
            .sort((a, b) => a.t - b.t);
          return { config: { threshold: batch.threshold, windowMs: batch.windowMs, periodMs: batch.periodMs }, points: merged };
        });
      }, onError),
      subscribeEvents(db, EVENT_LIMIT, (raw) => { setEvents(parseEvents(raw)); setLoaded((l) => ({ ...l, events: true })); }, onError),
      subscribeCommands(db, COMMAND_LIMIT, (raw) => { setRawCommands(raw); setLoaded((l) => ({ ...l, commands: true })); }, onError),
    ];
    const timer = window.setInterval(() => setNow(Date.now()), CLOCK_TICK_MS);
    return () => {
      stops.forEach((stop) => stop());
      window.clearInterval(timer);
    };
  }, []);

  const value: VaultData = {
    status,
    dial,
    vibration,
    events,
    commands: parseCommands(rawCommands, now),
    loading: !(loaded.status && loaded.events && loaded.commands),
    error,
    now,
  };
  return <VaultDataContext.Provider value={value}>{children}</VaultDataContext.Provider>;
}

export function useVaultData(): VaultData {
  const value = useContext(VaultDataContext);
  if (!value) throw new Error("VaultDataProvider is missing.");
  return value;
}
