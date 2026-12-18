import assert from 'node:assert/strict';
import { EventEmitter } from 'node:events';
import { after, before, describe, test } from 'node:test';
import { createApp } from '../src/app.js';
import { createIngest } from '../src/ingest.js';
import { createMemoryStore } from '../src/store/memory.js';

const quiet = { info() {}, warn() {}, error() {} };

describe('HTTP API', () => {
  let server;
  let base;
  let ingest;
  let bus;
  let clock = new Date('2026-12-14T08:00:00Z');
  const tick = (seconds) => { clock = new Date(clock.getTime() + seconds * 1000); };
  const publish = (topic, value) => ingest.handle(topic, Buffer.from(typeof value === 'string' ? value : JSON.stringify(value)));
  const get = async (path) => {
    const response = await fetch(base + path);
    return { status: response.status, body: await response.json(), headers: response.headers };
  };

  before(async () => {
    const store = createMemoryStore();
    bus = new EventEmitter();
    ingest = createIngest({ store, bus, log: quiet, now: () => clock });
    const app = createApp({ store, bus, ingest, mqttStatus: () => ({ connected: true }), webRoot: '' });
    server = app.listen(0, '127.0.0.1');
    await new Promise((resolve) => server.once('listening', resolve));
    base = `http://127.0.0.1:${server.address().port}`;
    server.closeStreams = app.closeStreams;
  });

  after(async () => {
    server.closeStreams();
    server.closeAllConnections();
    await new Promise((resolve) => server.close(resolve));
  });

  test('starts empty and healthy', async () => {
    assert.deepEqual((await get('/api/stations')).body, []);
    const health = await get('/api/health');
    assert.equal(health.status, 200);
    assert.equal(health.body.status, 'ok');
    assert.equal(health.body.fullThreshold, 90);
    assert.deepEqual(health.body.labels, ['organic', 'recyclable', 'non_recyclable']);
    assert.equal(health.body.retentionDays, 0, 'everything is kept unless RETENTION_DAYS is set');
  });

  test('a Station reports online, Fill level and Sort events', async () => {
    const ts = Math.floor(clock.getTime() / 1000);
    assert.deepEqual(await publish('smartbin/sb-01/online', 'true'), { accepted: true, duplicate: false });
    await publish('smartbin/sb-01/fill', { organic: 42, recyclable: 10, non_recyclable: 91, ts });
    tick(5);
    await publish('smartbin/sb-01/event', { eventId: '17-1', label: 'organic', confidence: 0.93, outcome: 'sorted', ts: ts + 5 });
    tick(5);
    await publish('smartbin/sb-01/event',
      { eventId: '17-2', label: 'non_recyclable', confidence: 0.87, outcome: 'rejected', reason: 'full', ts: ts + 10 });
    tick(5);
    await publish('smartbin/sb-01/event', { eventId: '17-3', outcome: 'rejected', reason: 'no_label' });

    const station = (await get('/api/stations/sb-01')).body;
    assert.equal(station.online, true);
    assert.deepEqual([station.fill.organic, station.fill.recyclable, station.fill.non_recyclable], [42, 10, 91]);
    assert.deepEqual(station.full, ['non_recyclable'], 'Full at 90 or more');
    assert.deepEqual((await get('/api/stations')).body.map((item) => item.stationId), ['sb-01']);

    const events = (await get('/api/stations/sb-01/events')).body;
    assert.deepEqual(events.map((event) => event.eventId), ['17-3', '17-2', '17-1']);
    assert.deepEqual(events[0], {
      stationId: 'sb-01', eventId: '17-3', label: null, confidence: null, outcome: 'rejected', reason: 'no_label',
      ts: clock.toISOString(), tsSource: 'backend', receivedAt: clock.toISOString(),
    });
    assert.equal(events[2].tsSource, 'station');
  });

  test('a duplicate Sort event is ignored, as the contract requires', async () => {
    const again = await publish('smartbin/sb-01/event', { eventId: '17-1', label: 'organic', confidence: 0.93, outcome: 'sorted' });
    assert.deepEqual(again, { accepted: true, duplicate: true });
    assert.equal((await get('/api/stations/sb-01/events')).body.length, 3);
    assert.equal((await get('/api/health')).body.counters.duplicateEvents, 1);
  });

  test('invalid messages are dropped and counted', async () => {
    const before = (await get('/api/health')).body.counters.invalid;
    for (const [topic, payload] of [
      ['smartbin/sb-01/event', '{not json'],
      ['smartbin/sb-01/event', { eventId: '17-9', outcome: 'sorted' }],
      ['smartbin/sb-01/fill', { organic: 200, recyclable: 1, non_recyclable: 1 }],
      ['smartbin/sb-01/online', '"yes"'],
      ['smartbin/sb 01/event', { eventId: '1-1', outcome: 'rejected', reason: 'no_label' }],
      ['other/topic', 'true'],
    ]) {
      assert.equal((await publish(topic, payload)).accepted, false, topic);
    }
    assert.equal((await get('/api/health')).body.counters.invalid, before + 6);
    assert.equal((await get('/api/stations/sb-01/events')).body.length, 3);
  });

  test('events can be filtered and paged', async () => {
    const path = '/api/stations/sb-01/events';
    assert.deepEqual((await get(`${path}?outcome=rejected`)).body.map((event) => event.eventId), ['17-3', '17-2']);
    assert.deepEqual((await get(`${path}?label=organic`)).body.map((event) => event.eventId), ['17-1']);
    const page = (await get(`${path}?limit=2`)).body;
    assert.deepEqual(page.map((event) => event.eventId), ['17-3', '17-2']);
    const next = (await get(`${path}?limit=2&before=${encodeURIComponent(page[1].ts)}`)).body;
    assert.deepEqual(next.map((event) => event.eventId), ['17-1']);
    assert.equal((await get('/api/events?limit=1')).body.length, 1);
    assert.equal((await get(`${path}?limit=1000`)).status, 200, 'the most one answer may hold');
  });

  test('stats and Fill level history', async () => {
    const stats = (await get('/api/stations/sb-01/stats?days=30')).body;
    assert.equal(stats.days, 30);
    assert.deepEqual([stats.total, stats.sorted, stats.rejected], [3, 1, 2]);
    assert.deepEqual(stats.sortedByLabel, { organic: 1, recyclable: 0, non_recyclable: 0 });
    assert.deepEqual(stats.rejectedByReason, { full: 1, no_label: 1 });
    const history = (await get('/api/stations/sb-01/fill?hours=720')).body;
    assert.equal(history.length, 1);
    assert.equal(history[0].non_recyclable, 91);
  });

  test('bad requests get a clear 400 or 404, never a 500', async () => {
    for (const path of ['/api/stations/sb-01/events?limit=0', '/api/stations/sb-01/events?limit=1001',
      '/api/stations/sb-01/events?limit=abc', '/api/stations/sb-01/events?limit=1&limit=2',
      '/api/stations/sb-01/events?outcome=done', '/api/stations/sb-01/events?label=glass',
      '/api/stations/sb-01/events?before=yesterday', '/api/stations/sb-01/stats?days=0',
      '/api/stations/sb-01/fill?hours=100000', '/api/stations/bad%20id', '/api/events?limit=-1']) {
      const response = await get(path);
      assert.equal(response.status, 400, path);
      assert.equal(typeof response.body.error, 'string');
    }
    for (const path of ['/api/stations/sb-99', '/api/stations/sb-99/events', '/api/stations/sb-99/stats', '/api/nope']) {
      assert.equal((await get(path)).status, 404, path);
    }
    assert.equal((await get('/api/health')).headers.get('x-powered-by'), null);
  });

  test('live stream pushes new Sort events and Station changes', async () => {
    const controller = new AbortController();
    const response = await fetch(`${base}/api/stream`, { signal: controller.signal });
    assert.equal(response.headers.get('content-type'), 'text/event-stream');
    const reader = response.body.getReader();
    const decoder = new TextDecoder();
    let text = '';
    const until = async (marker) => {
      while (!text.includes(marker)) {
        const { value, done } = await reader.read();
        if (done) throw new Error('stream ended');
        text += decoder.decode(value, { stream: true });
      }
    };
    await until('retry: 3000');
    assert.equal(bus.listenerCount('message'), 1);

    tick(60);
    await publish('smartbin/sb-01/event', { eventId: '17-4', label: 'recyclable', confidence: 0.71, outcome: 'sorted' });
    await publish('smartbin/sb-01/online', 'false');
    await until('"online":false');
    const messages = text.split('\n\n').filter((block) => block.startsWith('event: '))
      .map((block) => ({ type: block.split('\n')[0].slice(7), data: JSON.parse(block.split('\n')[1].slice(6)) }));
    assert.deepEqual(messages.map((message) => message.type), ['event', 'station']);
    assert.equal(messages[0].data.eventId, '17-4');
    assert.equal(messages[0].data.stationId, 'sb-01');
    assert.equal(messages[1].data.online, false);

    controller.abort();
    await new Promise((resolve) => setTimeout(resolve, 50));
    assert.equal(bus.listenerCount('message'), 0, 'a closed stream must stop listening');
  });
});
