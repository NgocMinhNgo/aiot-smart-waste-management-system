import assert from 'node:assert/strict';
import { test } from 'node:test';
import {
  fullCompartments, parseJson, parseTopic, validateEvent, validateFill, validateOnline,
} from '../src/contract.js';

const NOW = new Date('2026-12-14T08:00:00Z');
const TS = 1765263600; // the example in docs/contracts/mqtt.md

test('topics: smartbin/{stationId}/{event|fill|online}', () => {
  assert.deepEqual(parseTopic('smartbin/sb-01/event'), { stationId: 'sb-01', kind: 'event' });
  assert.deepEqual(parseTopic('smartbin/sb-01/fill'), { stationId: 'sb-01', kind: 'fill' });
  assert.deepEqual(parseTopic('smartbin/Station_2/online'), { stationId: 'Station_2', kind: 'online' });
  for (const topic of ['smartbin/sb-01', 'smartbin/sb-01/event/x', 'other/sb-01/event', 'smartbin//event',
    'smartbin/sb 01/event', 'smartbin/sb-01/status', 'smartbin/$SYS/event', `smartbin/${'a'.repeat(33)}/event`]) {
    assert.equal(parseTopic(topic), null, topic);
  }
});

test('event: the examples of the contract', () => {
  const rejected = validateEvent(
    { eventId: '17-42', label: 'recyclable', confidence: 0.87, outcome: 'rejected', reason: 'full', ts: TS }, NOW);
  assert.deepEqual(rejected, {
    ok: true,
    event: { eventId: '17-42', label: 'recyclable', confidence: 0.87, outcome: 'rejected', reason: 'full', ts: new Date(TS * 1000) },
  });
  const sorted = validateEvent({ eventId: '17-43', label: 'organic', confidence: 1, outcome: 'sorted' }, NOW);
  assert.deepEqual(sorted.event, { eventId: '17-43', label: 'organic', confidence: 1, outcome: 'sorted', reason: null, ts: null });
});

test('event: no_label carries no label and no confidence', () => {
  const bare = validateEvent({ eventId: '17-44', outcome: 'rejected', reason: 'no_label' }, NOW);
  assert.deepEqual(bare.event, { eventId: '17-44', label: null, confidence: null, outcome: 'rejected', reason: 'no_label', ts: null });
  const extra = validateEvent({ eventId: '17-45', outcome: 'rejected', reason: 'no_label', label: 'organic', confidence: 0.2 }, NOW);
  assert.equal(extra.ok, true);
  assert.equal(extra.event.label, null);
  assert.equal(extra.event.confidence, null);
});

test('event: exactly the JSON the DevKit firmware builds', () => {
  // Asserted byte for byte in firmware/test/native/test_events.cpp.
  const payloads = [
    '{"eventId":"17-42","label":"recyclable","confidence":0.870,"outcome":"rejected","reason":"full","ts":1765263600}',
    '{"eventId":"17-43","label":"organic","confidence":1.000,"outcome":"sorted"}',
    '{"eventId":"17-44","outcome":"rejected","reason":"no_label","ts":1765263600}',
    '{"eventId":"4294967295-4294967295","label":"non_recyclable","confidence":0.005,"outcome":"sorted","ts":1765263600}',
  ];
  for (const payload of payloads) {
    const json = parseJson(Buffer.from(payload));
    assert.equal(json.ok, true, payload);
    assert.equal(validateEvent(json.value, NOW).ok, true, payload);
  }
});

test('event: invalid payloads are refused', () => {
  const base = { eventId: '17-42', label: 'recyclable', confidence: 0.87, outcome: 'sorted' };
  const bad = [
    null, [], 'x', 42,
    { ...base, eventId: undefined }, { ...base, eventId: 42 }, { ...base, eventId: '' }, { ...base, eventId: 'a b' },
    { ...base, eventId: 'x'.repeat(65) },
    { ...base, outcome: 'done' }, { ...base, outcome: undefined },
    { ...base, label: 'glass' }, { ...base, label: undefined },
    { ...base, confidence: '0.87' }, { ...base, confidence: 1.01 }, { ...base, confidence: -0.1 },
    { ...base, confidence: null }, { ...base, confidence: Number.NaN },
    { ...base, reason: 'full' },
    { ...base, outcome: 'rejected' }, { ...base, outcome: 'rejected', reason: 'jam' },
    { ...base, outcome: 'rejected', reason: 'full', label: undefined },
    { ...base, ts: '1765263600' }, { ...base, ts: null },
  ];
  for (const value of bad) assert.equal(validateEvent(value, NOW).ok, false, JSON.stringify(value));
});

test('ts: a missing or implausible Station clock falls back to the receive time', () => {
  const base = { eventId: '1-1', label: 'organic', confidence: 0.9, outcome: 'sorted' };
  const future = Math.floor(NOW.getTime() / 1000);
  assert.equal(validateEvent(base, NOW).event.ts, null);
  assert.equal(validateEvent({ ...base, ts: 0 }, NOW).event.ts, null);
  assert.equal(validateEvent({ ...base, ts: 12345 }, NOW).event.ts, null, 'seconds since boot, not a real clock');
  assert.equal(validateEvent({ ...base, ts: future + 2 * 86400 }, NOW).event.ts, null);
  assert.deepEqual(validateEvent({ ...base, ts: future + 3600 }, NOW).event.ts, new Date((future + 3600) * 1000));
  assert.deepEqual(validateEvent({ ...base, ts: TS + 0.4 }, NOW).event.ts, new Date(TS * 1000));
});

test('fill: integers 0-100 or null for all three Compartments', () => {
  const ok = validateFill({ organic: 42, recyclable: 10, non_recyclable: 91, ts: TS }, NOW);
  assert.deepEqual(ok.fill, { organic: 42, recyclable: 10, non_recyclable: 91, ts: new Date(TS * 1000) });
  assert.deepEqual(validateFill({ organic: null, recyclable: 0, non_recyclable: 100 }, NOW).fill,
    { organic: null, recyclable: 0, non_recyclable: 100, ts: null });
  assert.equal(validateFill(parseJson('{"organic":42,"recyclable":null,"non_recyclable":91,"ts":1765263600}').value, NOW).ok, true,
    'the JSON the firmware builds');
  for (const value of [null, [], { organic: 42, recyclable: 10 }, { organic: 42.5, recyclable: 10, non_recyclable: 91 },
    { organic: -1, recyclable: 10, non_recyclable: 91 }, { organic: 101, recyclable: 10, non_recyclable: 91 },
    { organic: '42', recyclable: 10, non_recyclable: 91 }, { organic: 1, recyclable: 1, non_recyclable: 1, ts: 'now' }]) {
    assert.equal(validateFill(value, NOW).ok, false, JSON.stringify(value));
  }
});

test('Full is 90 % or more', () => {
  assert.deepEqual(fullCompartments({ organic: 89, recyclable: 90, non_recyclable: 100 }), ['recyclable', 'non_recyclable']);
  assert.deepEqual(fullCompartments({ organic: null, recyclable: 0, non_recyclable: 89 }), []);
  assert.deepEqual(fullCompartments(null), []);
});

test('online: only the JSON booleans', () => {
  assert.deepEqual(validateOnline(parseJson('true').value), { ok: true, online: true });
  assert.deepEqual(validateOnline(parseJson('false').value), { ok: true, online: false });
  for (const value of ['true', 1, 0, null, {}]) assert.equal(validateOnline(value).ok, false);
  assert.equal(parseJson('not json').ok, false);
  assert.equal(parseJson(Buffer.from([0xff, 0x7b])).ok, false);
});
