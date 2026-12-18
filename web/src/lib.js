// Names and small pure helpers. Label order = Compartment order A, B, C.
export const LABELS = [
  { key: 'organic', name: 'Hữu cơ' },
  { key: 'recyclable', name: 'Tái chế' },
  { key: 'non_recyclable', name: 'Tồn dư' },
];
export const LABEL_NAME = Object.fromEntries(LABELS.map(({ key, name }) => [key, name]));
export const REASON_NAME = { full: 'Ngăn đầy', no_label: 'Không nhận diện' };
export const EVENT_LIMIT = 50; // rows in the list of Sort events, and how many "Xem thêm" adds
export const EVENT_MAX = 1000; // the most the backend hands out in one answer

const two = (value) => String(value).padStart(2, '0');

// Today: 14:05:09. Another day: 13/12 14:05.
export function formatTime(iso, now = new Date()) {
  const time = new Date(iso);
  if (Number.isNaN(time.getTime())) return '—';
  const clock = `${two(time.getHours())}:${two(time.getMinutes())}`;
  if (time.toDateString() === now.toDateString()) return `${clock}:${two(time.getSeconds())}`;
  return `${two(time.getDate())}/${two(time.getMonth() + 1)} ${clock}`;
}

export function formatPercent(confidence) {
  return confidence === null || confidence === undefined ? '—' : `${Math.round(confidence * 100)}%`;
}

// A live Sort event goes on top; the same eventId never shows twice.
export function mergeEvent(events, event, limit = EVENT_LIMIT) {
  return [event, ...events.filter((known) => known.eventId !== event.eventId)]
    .sort((a, b) => new Date(b.ts) - new Date(a.ts))
    .slice(0, limit);
}

// The face a bin wears. Only `full` is a real state (the Station's own threshold);
// the others just make the drawing friendlier as the level rises.
export function binMood(level, fullAt) {
  if (level === null || level === undefined) return 'asleep';
  if (level >= fullAt) return 'full';
  if (level >= 75) return 'worried';
  if (level >= 50) return 'calm';
  return 'happy';
}
