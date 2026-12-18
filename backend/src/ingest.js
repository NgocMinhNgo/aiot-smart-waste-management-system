// Turns one MQTT message into store writes and live updates.
import { parseJson, parseTopic, validateEvent, validateFill, validateOnline } from './contract.js';

export function createIngest({ store, bus, log = console, now = () => new Date() }) {
  const counters = { events: 0, duplicateEvents: 0, fills: 0, repeatedFills: 0, online: 0, invalid: 0 };

  function reject(topic, reason) {
    counters.invalid += 1;
    log.warn(`[ingest] dropped ${topic}: ${reason}`);
    return { accepted: false, reason };
  }

  // Resolves with { accepted }. A bad message is dropped and never throws: only a
  // store failure throws, so the caller can leave the message unacknowledged.
  async function handle(topic, payload) {
    const target = parseTopic(topic);
    if (!target) return reject(topic, 'unknown topic');
    const json = parseJson(payload);
    if (!json.ok) return reject(topic, json.error);
    const receivedAt = now();
    const { stationId, kind } = target;

    if (kind === 'event') {
      const checked = validateEvent(json.value, receivedAt);
      if (!checked.ok) return reject(topic, checked.error);
      const stored = await store.recordEvent(stationId, checked.event, receivedAt);
      if (!stored) {
        counters.duplicateEvents += 1;
        return { accepted: true, duplicate: true };
      }
      counters.events += 1;
      const event = checked.event;
      bus.emit('message', {
        type: 'event', stationId,
        data: { stationId, ...event, ts: event.ts ?? receivedAt, tsSource: event.ts ? 'station' : 'backend', receivedAt },
      });
      return { accepted: true, duplicate: false };
    }

    if (kind === 'fill') {
      const checked = validateFill(json.value, receivedAt);
      if (!checked.ok) return reject(topic, checked.error);
      const stored = await store.recordFill(stationId, checked.fill, receivedAt);
      if (!stored) {
        counters.repeatedFills += 1;
        return { accepted: true, duplicate: true };
      }
      counters.fills += 1;
      bus.emit('message', { type: 'station', stationId, data: await store.getStation(stationId) });
      return { accepted: true, duplicate: false };
    }

    const checked = validateOnline(json.value);
    if (!checked.ok) return reject(topic, checked.error);
    const changed = await store.setOnline(stationId, checked.online, receivedAt);
    if (changed) {
      counters.online += 1;
      bus.emit('message', { type: 'station', stationId, data: await store.getStation(stationId) });
    }
    return { accepted: true, duplicate: !changed };
  }

  return { handle, counters };
}
