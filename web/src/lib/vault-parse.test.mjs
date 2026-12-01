import test from "node:test";
import assert from "node:assert/strict";
import { formatVaultCode, isOnline, parseCommandRequest, parseCommands, parseDial, parseEvents, parseStatus, parseVibration, toView, vibrationPoints, vibrationSeries } from "./vault-parse.ts";

const NOW = 1_800_000_000_000;
const goodStatus = { state: "LOCKED", failed: 0, alarm: false, silenced: false, entry: 0, remaining: 0, stm32: "up", rssi: -55, updatedAt: NOW - 1000 };

test("valid status parses and is online", () => {
  const status = parseStatus(goodStatus);
  assert.equal(status?.state, "LOCKED");
  assert.equal(status?.controllerLink, "online");
  assert.equal(isOnline(status, NOW), true);
});

test("malformed status is rejected", () => {
  assert.equal(parseStatus(null), null);
  assert.equal(parseStatus({ ...goodStatus, state: "OPEN" }), null);
  assert.equal(parseStatus({ ...goodStatus, failed: -1 }), null);
  assert.equal(parseStatus({ ...goodStatus, alarm: "yes" }), null);
  assert.equal(parseStatus({ ...goodStatus, stm32: "maybe" }), null);
  assert.equal(parseStatus({ ...goodStatus, updatedAt: "now" }), null);
});

test("stale status, controller link down, or UNKNOWN state is offline", () => {
  assert.equal(isOnline(parseStatus({ ...goodStatus, updatedAt: NOW - 60_000 }), NOW), false);
  assert.equal(isOnline(parseStatus({ ...goodStatus, stm32: "down" }), NOW), false);
  assert.equal(isOnline(parseStatus({ ...goodStatus, state: "UNKNOWN" }), NOW), false);
  assert.equal(toView(null, null, NOW).connection, "offline");
});

test("view shows the live dial and entry progress while online", () => {
  const dial = parseDial({ position: 27, direction: "CW", updatedAt: NOW - 200 });
  const entering = toView(parseStatus({ ...goodStatus, state: "ENTERING", entry: 2 }), dial, NOW);
  assert.deepEqual(entering, { mode: "locked", connection: "online", entry: 2, position: 27, direction: "CW" });
  assert.equal(toView(parseStatus({ ...goodStatus, state: "ALARM", alarm: true }), null, NOW).mode, "alarm");
  assert.equal(toView(parseStatus({ ...goodStatus, updatedAt: NOW - 60_000 }), dial, NOW).position, 0);
});

test("malformed dial data is rejected", () => {
  assert.equal(parseDial({ position: 100, direction: "CW", updatedAt: NOW }), null);
  assert.equal(parseDial({ position: 5, direction: "LEFT", updatedAt: NOW }), null);
  assert.equal(parseDial({ position: 5, direction: "CW" }), null);
});

test("events are validated, described, and sorted newest first", () => {
  const events = parseEvents({
    a: { name: "TAMPER", at: NOW - 5000 },
    b: { name: "UNLOCK_OK", at: NOW - 1000 },
    bad1: { name: "rm -rf", at: NOW },
    bad2: { name: "TAMPER" },
    "bad id!": { name: "BOOT", at: NOW },
  });
  assert.deepEqual(events.map((event) => event.id), ["b", "a"]);
  assert.equal(events[1].severity, "critical");
  assert.equal(events[1].type, "tamper");
});

test("unanswered commands past expiry are shown as failed, never executed", () => {
  const commands = parseCommands({
    old: { kind: "lockout", status: "pending", createdAt: NOW - 120_000, expiresAt: NOW - 90_000 },
    sent: { kind: "silence", status: "acknowledged", createdAt: NOW - 2000, expiresAt: NOW + 28_000 },
    done: { kind: "silence", status: "executed", reason: "OK", createdAt: NOW - 200_000, expiresAt: NOW - 170_000 },
    junk: { kind: "unlock", status: "pending", createdAt: NOW, expiresAt: NOW },
  }, NOW);
  assert.deepEqual(commands.map((command) => command.id), ["sent", "old", "done"]);
  assert.equal(commands.find((command) => command.id === "old")?.status, "failed");
  assert.equal(commands.find((command) => command.id === "old")?.reason, "EXPIRED");
  assert.equal(commands.find((command) => command.id === "sent")?.status, "acknowledged");
  assert.equal(commands.find((command) => command.id === "done")?.status, "executed");
});

test("only lockout, silence and code requests are accepted; there is no unlock", () => {
  assert.deepEqual(parseCommandRequest({ kind: "lockout" }), { kind: "lockout" });
  assert.deepEqual(parseCommandRequest({ kind: "silence" }), { kind: "silence" });
  assert.equal(parseCommandRequest({ kind: "unlock" }), null);
  assert.equal(parseCommandRequest("lockout"), null);
});

test("code change requests need two valid 3-number codes (0-99)", () => {
  assert.deepEqual(parseCommandRequest({ kind: "code", current: [12, 5, 30], next: [0, 99, 7] }),
    { kind: "code", current: [12, 5, 30], next: [0, 99, 7] });
  assert.equal(parseCommandRequest({ kind: "code", current: [12, 5, 30] }), null);
  assert.equal(parseCommandRequest({ kind: "code", current: [12, 5, 30], next: [1, 2] }), null);
  assert.equal(parseCommandRequest({ kind: "code", current: [12, 5, 30], next: [1, 2, 100] }), null);
  assert.equal(parseCommandRequest({ kind: "code", current: [12, 5, 30], next: [1, 2.5, 3] }), null);
  assert.equal(parseCommandRequest({ kind: "code", current: [12, 5, 30], next: ["1", 2, 3] }), null);
  assert.equal(formatVaultCode([1, 22, 3]), "1-22-3");
});

test("vibration batches are validated (array or object form)", () => {
  const good = { threshold: 3, windowMs: 500, periodMs: 250, samples: [0, 2, 5, 1], at: NOW };
  assert.deepEqual(parseVibration(good)?.samples, [0, 2, 5, 1]);
  assert.deepEqual(parseVibration({ ...good, samples: { 0: 1, 1: 0 } })?.samples, [1, 0]);
  assert.equal(parseVibration({ ...good, samples: [1, 100] }), null);
  assert.equal(parseVibration({ ...good, samples: [] }), null);
  assert.equal(parseVibration({ ...good, threshold: 0 }), null);
});

test("vibration series uses the trigger window and fills gaps with zero", () => {
  const batch = parseVibration({ threshold: 3, windowMs: 500, periodMs: 250, samples: [0, 2, 1, 0], at: NOW });
  const points = vibrationPoints(batch);
  assert.deepEqual(points.map((p) => p.t), [NOW - 750, NOW - 500, NOW - 250, NOW]);
  const series = vibrationSeries(points, batch, NOW, 2000);
  const at = (t) => series.find((p) => p.t === t)?.level;
  assert.equal(at(NOW - 500), 2);   // 0 + 2
  assert.equal(at(NOW - 250), 3);   // 2 + 1 -> reaches the trigger
  assert.equal(at(NOW), 1);         // 1 + 0
  assert.equal(at(NOW - 2000), 0);  // no data -> quiet
});
