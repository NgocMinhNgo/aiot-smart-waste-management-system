import { expect, test } from 'vitest';
import { binMood, formatPercent, formatTime, mergeEvent } from './lib.js';

test('time: clock today, date and clock on another day', () => {
  const now = new Date(2026, 11, 14, 15, 0, 0);
  expect(formatTime(new Date(2026, 11, 14, 9, 5, 7).toISOString(), now)).toBe('09:05:07');
  expect(formatTime(new Date(2026, 11, 13, 23, 59, 30).toISOString(), now)).toBe('13/12 23:59');
  expect(formatTime('not a date', now)).toBe('—');
});

test('confidence: whole percent, dash when there is none', () => {
  expect(formatPercent(0.874)).toBe('87%');
  expect(formatPercent(1)).toBe('100%');
  expect(formatPercent(0)).toBe('0%');
  expect(formatPercent(null)).toBe('—');
});

test('a live event goes on top, once, and the list stays bounded', () => {
  const at = (minute) => new Date(2026, 11, 14, 10, minute).toISOString();
  const known = [
    { eventId: '1-2', ts: at(2) },
    { eventId: '1-1', ts: at(1) },
  ];
  expect(mergeEvent(known, { eventId: '1-3', ts: at(3) }).map((event) => event.eventId)).toEqual(['1-3', '1-2', '1-1']);
  expect(mergeEvent(known, { eventId: '1-2', ts: at(2) })).toHaveLength(2);
  // An event buffered offline arrives late but belongs further down.
  expect(mergeEvent(known, { eventId: '1-0', ts: at(0) }).map((event) => event.eventId)).toEqual(['1-2', '1-1', '1-0']);
  expect(mergeEvent(known, { eventId: '1-3', ts: at(3) }, 2).map((event) => event.eventId)).toEqual(['1-3', '1-2']);
});

test('bin face: asleep without a reading, stuffed exactly from the Full threshold', () => {
  expect(binMood(null, 90)).toBe('asleep');
  expect(binMood(undefined, 90)).toBe('asleep');
  expect(binMood(0, 90)).toBe('happy');
  expect(binMood(49, 90)).toBe('happy');
  expect(binMood(50, 90)).toBe('calm');
  expect(binMood(75, 90)).toBe('worried');
  expect(binMood(89, 90)).toBe('worried');
  expect(binMood(90, 90)).toBe('full');
  expect(binMood(100, 90)).toBe('full');
  expect(binMood(80, 80)).toBe('full'); // the threshold comes from the backend, not from here
});
