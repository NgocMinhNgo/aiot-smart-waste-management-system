// In-memory store with the same behaviour as the MongoDB store.
// Used by the tests and by `STORE=memory`, which runs the backend with no database.
import { LABELS } from '../contract.js';

const sameFill = (a, b) =>
  Boolean(a && b) && LABELS.every((label) => a[label] === b[label]) && a.ts.getTime() === b.ts.getTime();

export function createMemoryStore({ retentionDays = 0 } = {}) {
  const stations = new Map();
  let events = [];
  const eventKeys = new Set();
  let fills = [];
  const keepMs = retentionDays * 86400e3;
  let prunedAt = -Infinity;

  // Same rule as the TTL indexes of the MongoDB store: a Sort event or Fill level reading goes
  // `retentionDays` after the backend received it, checked about once a minute as messages arrive.
  // The Station itself, with its latest Fill level, stays.
  function prune(now) {
    if (!keepMs || now.getTime() - prunedAt < 60e3) return;
    prunedAt = now.getTime();
    const fresh = (row) => row.receivedAt.getTime() >= prunedAt - keepMs;
    for (const event of events) {
      if (!fresh(event)) eventKeys.delete(`${event.stationId}\n${event.eventId}`);
    }
    events = events.filter(fresh);
    fills = fills.filter(fresh);
  }

  function touch(stationId, receivedAt) {
    prune(receivedAt);
    let station = stations.get(stationId);
    if (!station) {
      station = {
        stationId, online: null, onlineChangedAt: null, fill: null,
        firstSeenAt: receivedAt, lastSeenAt: receivedAt,
      };
      stations.set(stationId, station);
    }
    if (receivedAt > station.lastSeenAt) station.lastSeenAt = receivedAt;
    return station;
  }

  const copyStation = (station) => ({ ...station, fill: station.fill && { ...station.fill } });
  const newestFirst = (a, b) => b.ts - a.ts || b.receivedAt - a.receivedAt;

  return {
    kind: 'memory',
    retentionDays,

    async recordEvent(stationId, event, receivedAt) {
      touch(stationId, receivedAt);
      const key = `${stationId}\n${event.eventId}`;
      if (eventKeys.has(key)) return false;
      eventKeys.add(key);
      events.push({
        stationId, ...event, ts: event.ts ?? receivedAt, tsSource: event.ts ? 'station' : 'backend', receivedAt,
      });
      return true;
    },

    async recordFill(stationId, fill, receivedAt) {
      const station = touch(stationId, receivedAt);
      const reading = { ...fill, ts: fill.ts ?? receivedAt, tsSource: fill.ts ? 'station' : 'backend', receivedAt };
      // A retained message is delivered again on every subscribe: store a reading once.
      const repeated = fill.ts
        ? sameFill(station.fill, reading)
        : Boolean(station.fill) && station.fill.tsSource === 'backend' && LABELS.every((l) => station.fill[l] === fill[l]);
      if (repeated) return false;
      station.fill = reading;
      fills.push({ stationId, ...reading });
      return true;
    },

    async setOnline(stationId, online, receivedAt) {
      const station = touch(stationId, receivedAt);
      if (station.online === online) return false;
      station.online = online;
      station.onlineChangedAt = receivedAt;
      return true;
    },

    async listStations() {
      return [...stations.values()].sort((a, b) => a.stationId.localeCompare(b.stationId)).map(copyStation);
    },

    async getStation(stationId) {
      const station = stations.get(stationId);
      return station ? copyStation(station) : null;
    },

    async listEvents({ stationId, limit = 50, before, outcome, label } = {}) {
      return events
        .filter((event) =>
          (!stationId || event.stationId === stationId) && (!before || event.ts < before) &&
          (!outcome || event.outcome === outcome) && (!label || event.label === label))
        .sort(newestFirst)
        .slice(0, limit)
        .map((event) => ({ ...event }));
    },

    // Oldest first. With `carryIn`, the last reading before `since` comes first, so a
    // chart knows the level at the left edge of its window.
    async fillHistory(stationId, { since, limit = 500, carryIn = false } = {}) {
      const own = fills.filter((fill) => fill.stationId === stationId).sort(newestFirst);
      const rows = own.filter((fill) => !since || fill.ts >= since).slice(0, limit).reverse();
      const before = carryIn && since ? own.find((fill) => fill.ts < since) : undefined;
      return [...(before ? [before] : []), ...rows].map((fill) => ({ ...fill }));
    },

    async stats(stationId, since) {
      const result = {
        total: 0, sorted: 0, rejected: 0,
        sortedByLabel: Object.fromEntries(LABELS.map((label) => [label, 0])),
        rejectedByReason: { full: 0, no_label: 0 },
      };
      for (const event of events) {
        if (event.stationId !== stationId || (since && event.ts < since)) continue;
        result.total += 1;
        result[event.outcome] += 1;
        if (event.outcome === 'sorted') result.sortedByLabel[event.label] += 1;
        else result.rejectedByReason[event.reason] += 1;
      }
      return result;
    },

    async ping() {},
    async close() {},
  };
}
