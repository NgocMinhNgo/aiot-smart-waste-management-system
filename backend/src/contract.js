// Validation of what a Station publishes, as written in docs/contracts/mqtt.md.
// Pure functions: no I/O, so the same rules serve the MQTT ingest and the tests.

export const LABELS = Object.freeze(['organic', 'recyclable', 'non_recyclable']);
export const OUTCOMES = Object.freeze(['sorted', 'rejected']);
export const REASONS = Object.freeze(['full', 'no_label']);
export const FULL_THRESHOLD = 90;
export const TOPIC_FILTERS = Object.freeze(['smartbin/+/event', 'smartbin/+/fill', 'smartbin/+/online']);

const STATION_ID = /^[A-Za-z0-9][A-Za-z0-9_-]{0,31}$/;
const EVENT_ID = /^[A-Za-z0-9][A-Za-z0-9_.:-]{0,63}$/;
const KINDS = new Set(['event', 'fill', 'online']);
// A Station clock that was never synced omits `ts`. A clock that is plainly wrong
// (before this project existed, or in the future) is treated the same way.
const TS_MIN = Date.UTC(2024, 0, 1) / 1000;
const TS_FUTURE_SLACK = 24 * 60 * 60;

export function isStationId(value) {
  return typeof value === 'string' && STATION_ID.test(value);
}

export function parseTopic(topic) {
  const parts = String(topic).split('/');
  if (parts.length !== 3 || parts[0] !== 'smartbin' || !isStationId(parts[1]) || !KINDS.has(parts[2])) {
    return null;
  }
  return { stationId: parts[1], kind: parts[2] };
}

export function parseJson(payload) {
  try {
    return { ok: true, value: JSON.parse(Buffer.isBuffer(payload) ? payload.toString('utf8') : String(payload)) };
  } catch {
    return { ok: false, error: 'payload is not JSON' };
  }
}

const fail = (error) => ({ ok: false, error });
const isObject = (value) => value !== null && typeof value === 'object' && !Array.isArray(value);

// Returns { ok, ts } where ts is a Date from the Station clock, or null to use the receive time.
function readTs(value, now) {
  if (value === undefined) return { ok: true, ts: null };
  if (typeof value !== 'number' || !Number.isFinite(value)) return fail('ts must be Unix seconds');
  if (value < TS_MIN || value > now.getTime() / 1000 + TS_FUTURE_SLACK) return { ok: true, ts: null };
  return { ok: true, ts: new Date(Math.round(value) * 1000) };
}

export function validateEvent(value, now = new Date()) {
  if (!isObject(value)) return fail('event must be an object');
  if (typeof value.eventId !== 'string' || !EVENT_ID.test(value.eventId)) return fail('invalid eventId');
  if (!OUTCOMES.includes(value.outcome)) return fail('outcome must be sorted or rejected');

  let reason = null;
  if (value.outcome === 'rejected') {
    if (!REASONS.includes(value.reason)) return fail('a rejected event needs reason full or no_label');
    reason = value.reason;
  } else if (value.reason !== undefined) {
    return fail('reason is only allowed on a rejected event');
  }

  // With no_label the camera board gave no usable answer: label and confidence are omitted.
  let label = null;
  let confidence = null;
  if (reason !== 'no_label') {
    if (!LABELS.includes(value.label)) return fail('invalid label');
    if (typeof value.confidence !== 'number' || !(value.confidence >= 0 && value.confidence <= 1)) {
      return fail('confidence must be a number from 0 to 1');
    }
    label = value.label;
    confidence = value.confidence;
  }

  const ts = readTs(value.ts, now);
  if (!ts.ok) return ts;
  return { ok: true, event: { eventId: value.eventId, label, confidence, outcome: value.outcome, reason, ts: ts.ts } };
}

export function validateFill(value, now = new Date()) {
  if (!isObject(value)) return fail('fill must be an object');
  const fill = {};
  for (const label of LABELS) {
    const level = value[label];
    if (level !== null && !(Number.isInteger(level) && level >= 0 && level <= 100)) {
      return fail(`${label} must be an integer from 0 to 100, or null`);
    }
    fill[label] = level;
  }
  const ts = readTs(value.ts, now);
  if (!ts.ok) return ts;
  return { ok: true, fill: { ...fill, ts: ts.ts } };
}

export function validateOnline(value) {
  return typeof value === 'boolean' ? { ok: true, online: value } : fail('online must be true or false');
}

export function fullCompartments(fill) {
  return fill ? LABELS.filter((label) => fill[label] !== null && fill[label] >= FULL_THRESHOLD) : [];
}
