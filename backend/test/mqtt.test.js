// End to end over a real MQTT connection, with a broker running inside the test process.
import assert from 'node:assert/strict';
import { EventEmitter, once } from 'node:events';
import net from 'node:net';
import { after, before, describe, test } from 'node:test';
import { Aedes } from 'aedes';
import mqtt from 'mqtt';
import { createIngest } from '../src/ingest.js';
import { startMqtt } from '../src/mqtt.js';
import { createMemoryStore } from '../src/store/memory.js';

const quiet = { info() {}, warn() {}, error() {} };
const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

async function eventually(check, message, timeoutMs = 5000) {
  const deadline = Date.now() + timeoutMs;
  for (;;) {
    const value = await check();
    if (value) return value;
    if (Date.now() > deadline) assert.fail(`timed out: ${message}`);
    await sleep(20);
  }
}

describe('MQTT ingest', () => {
  let broker;
  let tcp;
  let url;
  let store;
  let ingest;
  let backend;
  const open = [];

  async function station(stationId, options = {}) {
    const client = mqtt.connect(url, {
      clientId: `smartbin-${stationId}`, clean: true, reconnectPeriod: 0,
      will: { topic: `smartbin/${stationId}/online`, payload: 'false', qos: 1, retain: true },
      ...options,
    });
    open.push(client);
    await once(client, 'connect');
    return client;
  }

  const startBackend = (overrides = {}) => startMqtt({ url, ingest, log: quiet, storeRetryDelayMs: 20, ...overrides });

  before(async () => {
    broker = await Aedes.createBroker();
    tcp = net.createServer(broker.handle);
    await new Promise((resolve) => tcp.listen(0, '127.0.0.1', resolve));
    url = `mqtt://127.0.0.1:${tcp.address().port}`;
    store = createMemoryStore();
    ingest = createIngest({ store, bus: new EventEmitter(), log: quiet });
    backend = startBackend();
    await once(backend.client, 'connect');
    await sleep(100); // let the SUBACK arrive
  });

  after(async () => {
    await backend.close();
    await Promise.all(open.map((client) => client.endAsync(true)));
    await new Promise((resolve) => broker.close(resolve));
    await new Promise((resolve) => tcp.close(resolve));
  });

  test('online, Fill level and Sort events reach the store', async () => {
    const client = await station('sb-01');
    await client.publishAsync('smartbin/sb-01/online', 'true', { qos: 1, retain: true });
    await client.publishAsync('smartbin/sb-01/fill',
      '{"organic":42,"recyclable":10,"non_recyclable":91,"ts":1765263600}', { qos: 1, retain: true });
    await client.publishAsync('smartbin/sb-01/event',
      '{"eventId":"17-42","label":"recyclable","confidence":0.870,"outcome":"sorted","ts":1765263600}', { qos: 1 });

    await eventually(async () => (await store.listEvents({ stationId: 'sb-01' })).length === 1, 'event stored');
    const found = await store.getStation('sb-01');
    assert.equal(found.online, true);
    assert.equal(found.fill.non_recyclable, 91);
    const [event] = await store.listEvents({ stationId: 'sb-01' });
    assert.equal(event.label, 'recyclable');
    assert.deepEqual(event.ts, new Date(1765263600 * 1000));
    assert.equal(backend.status().connected, true);
  });

  test('re-sent events are stored once', async () => {
    const client = await station('sb-02');
    const payload = '{"eventId":"3-1","label":"organic","confidence":0.910,"outcome":"sorted"}';
    for (let i = 0; i < 3; i += 1) await client.publishAsync('smartbin/sb-02/event', payload, { qos: 1 });
    await client.publishAsync('smartbin/sb-02/event', '{"eventId":"3-2","outcome":"rejected","reason":"no_label"}', { qos: 1 });
    await eventually(async () => (await store.listEvents({ stationId: 'sb-02' })).length === 2, 'two distinct events');
    await sleep(100);
    assert.equal((await store.listEvents({ stationId: 'sb-02' })).length, 2);
    assert.equal(ingest.counters.duplicateEvents, 2);
  });

  test('a Station that drops without saying goodbye goes offline through its Last Will', async () => {
    const client = await station('sb-03');
    await client.publishAsync('smartbin/sb-03/online', 'true', { qos: 1, retain: true });
    await eventually(async () => (await store.getStation('sb-03'))?.online === true, 'online');
    client.stream.destroy(); // power cut: no DISCONNECT packet
    await eventually(async () => (await store.getStation('sb-03'))?.online === false, 'offline by Last Will');
  });

  test('a bad message does not stop the ones after it', async () => {
    const client = await station('sb-04');
    await client.publishAsync('smartbin/sb-04/event', 'garbage', { qos: 1 });
    await client.publishAsync('smartbin/sb-04/event', '{"eventId":"1-1","outcome":"sorted"}', { qos: 1 });
    await client.publishAsync('smartbin/sb-04/event', '{"eventId":"1-2","label":"organic","confidence":0.5,"outcome":"sorted"}', { qos: 1 });
    await eventually(async () => (await store.listEvents({ stationId: 'sb-04' })).length === 1, 'valid event stored');
    assert.ok(ingest.counters.invalid >= 2);
  });

  test('events published while the backend is down are delivered when it returns', async () => {
    await backend.close();
    const client = await station('sb-05');
    await client.publishAsync('smartbin/sb-05/event', '{"eventId":"8-1","label":"organic","confidence":0.8,"outcome":"sorted"}', { qos: 1 });
    await client.publishAsync('smartbin/sb-05/event', '{"eventId":"8-2","label":"organic","confidence":0.8,"outcome":"sorted"}', { qos: 1 });
    await sleep(100);
    assert.equal((await store.listEvents({ stationId: 'sb-05' })).length, 0);

    backend = startBackend();
    await eventually(async () => (await store.listEvents({ stationId: 'sb-05' })).length === 2, 'queued events delivered');
  });

  test('a message is acknowledged only once it is stored', async () => {
    const realRecord = store.recordEvent;
    let failures = 2;
    store.recordEvent = async (...args) => {
      if (failures > 0) {
        failures -= 1;
        throw new Error('database unavailable');
      }
      return realRecord(...args);
    };
    try {
      const client = await station('sb-06');
      await client.publishAsync('smartbin/sb-06/event', '{"eventId":"2-1","label":"organic","confidence":0.8,"outcome":"sorted"}', { qos: 1 });
      await eventually(async () => (await store.listEvents({ stationId: 'sb-06' })).length === 1, 'stored after retries');
      assert.equal(failures, 0);
    } finally {
      store.recordEvent = realRecord;
    }
  });
});
