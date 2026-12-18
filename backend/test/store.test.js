// One behaviour suite for both stores. MongoDB runs only when MONGODB_URI_TEST is set, e.g.
//   MONGODB_URI_TEST=mongodb://127.0.0.1:27017 npm test
import assert from 'node:assert/strict';
import { after, before, describe, test } from 'node:test';
import { createMemoryStore } from '../src/store/memory.js';
import { createMongoStore } from '../src/store/mongo.js';

const at = (iso) => new Date(iso);
const sorted = (eventId, label, ts) => ({ eventId, label, confidence: 0.9, outcome: 'sorted', reason: null, ts });

function suite(name, open, options = {}) {
  describe(name, options, () => {
    let store;
    before(async () => { store = await open(); });
    after(async () => { await store?.dropAll?.(); await store?.close(); });

    test('a Station appears with its first message', async () => {
      assert.deepEqual(await store.listStations(), []);
      assert.equal(await store.getStation('sb-01'), null);
      assert.equal(await store.setOnline('sb-01', true, at('2026-12-14T08:00:00Z')), true);
      const station = await store.getStation('sb-01');
      assert.equal(station.stationId, 'sb-01');
      assert.equal(station.online, true);
      assert.deepEqual(station.onlineChangedAt, at('2026-12-14T08:00:00Z'));
      assert.deepEqual(station.firstSeenAt, at('2026-12-14T08:00:00Z'));
      assert.equal(station.fill, null);
      assert.equal('_id' in station, false);
    });

    test('online: a repeated value keeps the time of the change', async () => {
      assert.equal(await store.setOnline('sb-01', true, at('2026-12-14T08:05:00Z')), false);
      let station = await store.getStation('sb-01');
      assert.deepEqual(station.onlineChangedAt, at('2026-12-14T08:00:00Z'));
      assert.deepEqual(station.lastSeenAt, at('2026-12-14T08:05:00Z'));
      assert.equal(await store.setOnline('sb-01', false, at('2026-12-14T08:06:00Z')), true);
      station = await store.getStation('sb-01');
      assert.equal(station.online, false);
      assert.deepEqual(station.onlineChangedAt, at('2026-12-14T08:06:00Z'));
    });

    test('events: stored once per (stationId, eventId)', async () => {
      const event = sorted('17-1', 'organic', at('2026-12-14T08:10:00Z'));
      assert.equal(await store.recordEvent('sb-01', event, at('2026-12-14T08:10:01Z')), true);
      assert.equal(await store.recordEvent('sb-01', event, at('2026-12-14T08:10:02Z')), false, 'QoS 1 duplicate');
      assert.equal(await store.recordEvent('sb-02', event, at('2026-12-14T08:10:03Z')), true, 'same eventId, other Station');
      const events = await store.listEvents({ stationId: 'sb-01' });
      assert.equal(events.length, 1);
      assert.deepEqual(events[0], {
        stationId: 'sb-01', ...event, tsSource: 'station', receivedAt: at('2026-12-14T08:10:01Z'),
      });
    });

    test('events: without a Station clock the receive time is used', async () => {
      const event = { eventId: '17-2', label: null, confidence: null, outcome: 'rejected', reason: 'no_label', ts: null };
      await store.recordEvent('sb-01', event, at('2026-12-14T08:11:00Z'));
      const [latest] = await store.listEvents({ stationId: 'sb-01', limit: 1 });
      assert.equal(latest.eventId, '17-2');
      assert.equal(latest.tsSource, 'backend');
      assert.deepEqual(latest.ts, at('2026-12-14T08:11:00Z'));
    });

    test('events: newest first by Station time, with filters and paging', async () => {
      // Buffered offline and delivered late: the Station time decides the order.
      await store.recordEvent('sb-01', sorted('17-0', 'recyclable', at('2026-12-14T08:09:00Z')), at('2026-12-14T08:30:00Z'));
      await store.recordEvent('sb-01',
        { eventId: '17-3', label: 'recyclable', confidence: 0.7, outcome: 'rejected', reason: 'full', ts: at('2026-12-14T08:12:00Z') },
        at('2026-12-14T08:12:01Z'));
      const ids = async (filter) => (await store.listEvents({ stationId: 'sb-01', ...filter })).map((event) => event.eventId);
      assert.deepEqual(await ids({}), ['17-3', '17-2', '17-1', '17-0']);
      assert.deepEqual(await ids({ limit: 2 }), ['17-3', '17-2']);
      assert.deepEqual(await ids({ before: at('2026-12-14T08:11:00Z') }), ['17-1', '17-0']);
      assert.deepEqual(await ids({ outcome: 'rejected' }), ['17-3', '17-2']);
      assert.deepEqual(await ids({ label: 'recyclable' }), ['17-3', '17-0']);
      assert.deepEqual(await ids({ label: 'recyclable', outcome: 'sorted' }), ['17-0']);
      assert.equal((await store.listEvents({})).length, 5, 'all Stations');
    });

    test('stats: counts by outcome, Label and reason since a time', async () => {
      assert.deepEqual(await store.stats('sb-01'), {
        total: 4, sorted: 2, rejected: 2,
        sortedByLabel: { organic: 1, recyclable: 1, non_recyclable: 0 },
        rejectedByReason: { full: 1, no_label: 1 },
      });
      const recent = await store.stats('sb-01', at('2026-12-14T08:10:30Z'));
      assert.deepEqual([recent.total, recent.sorted, recent.rejected], [2, 0, 2]);
      assert.equal((await store.stats('unknown')).total, 0);
    });

    test('fill: latest value on the Station, history without retained repeats', async () => {
      const first = { organic: 42, recyclable: 10, non_recyclable: 91, ts: at('2026-12-14T09:00:00Z') };
      assert.equal(await store.recordFill('sb-01', first, at('2026-12-14T09:00:01Z')), true);
      assert.equal(await store.recordFill('sb-01', first, at('2026-12-14T09:30:00Z')), false, 'retained message seen again');
      const second = { organic: 47, recyclable: null, non_recyclable: 91, ts: at('2026-12-14T09:40:00Z') };
      assert.equal(await store.recordFill('sb-01', second, at('2026-12-14T09:40:01Z')), true);
      // A reconnect sends the same levels with a new time: that is a new reading.
      assert.equal(await store.recordFill('sb-01', { ...second, ts: at('2026-12-14T10:00:00Z') }, at('2026-12-14T10:00:01Z')), true);

      const station = await store.getStation('sb-01');
      assert.deepEqual(station.fill, {
        organic: 47, recyclable: null, non_recyclable: 91, ts: at('2026-12-14T10:00:00Z'),
        tsSource: 'station', receivedAt: at('2026-12-14T10:00:01Z'),
      });
      const history = await store.fillHistory('sb-01');
      assert.deepEqual(history.map((fill) => fill.organic), [42, 47, 47], 'oldest first');
      assert.equal('_id' in history[0], false);
      assert.equal((await store.fillHistory('sb-01', { since: at('2026-12-14T09:30:00Z') })).length, 2);
      // For a chart: also the last reading before the window, so the line starts at its left edge.
      const window = await store.fillHistory('sb-01', { since: at('2026-12-14T09:30:00Z'), carryIn: true });
      assert.deepEqual(window.map((fill) => fill.ts.toISOString().slice(11, 16)), ['09:00', '09:40', '10:00']);
      assert.equal((await store.fillHistory('sb-01', { since: at('2026-12-14T08:00:00Z'), carryIn: true })).length, 3,
        'nothing before the window: nothing to carry in');
    });

    test('fill: without a Station clock an unchanged level is stored once', async () => {
      const levels = { organic: 1, recyclable: 2, non_recyclable: 3, ts: null };
      assert.equal(await store.recordFill('sb-03', levels, at('2026-12-14T09:00:00Z')), true);
      assert.equal(await store.recordFill('sb-03', levels, at('2026-12-14T09:05:00Z')), false);
      assert.equal(await store.recordFill('sb-03', { ...levels, organic: 6 }, at('2026-12-14T09:06:00Z')), true);
      assert.equal((await store.fillHistory('sb-03')).length, 2);
      const station = await store.getStation('sb-03');
      assert.equal(station.online, null, 'online state unknown until the Station says so');
      assert.equal(station.fill.tsSource, 'backend');
    });

    test('Stations are listed by ID', async () => {
      assert.deepEqual((await store.listStations()).map((station) => station.stationId), ['sb-01', 'sb-02', 'sb-03']);
    });
  });
}

suite('memory store', async () => createMemoryStore());

describe('retention', () => {
  const day = 86400e3;
  const start = at('2026-12-14T08:00:00Z');
  const later = (days, seconds = 0) => new Date(start.getTime() + days * day + seconds * 1000);

  test('memory store: Sort events and Fill level readings go after RETENTION_DAYS, the Station stays', async () => {
    const store = createMemoryStore({ retentionDays: 30 });
    assert.equal(store.retentionDays, 30);
    await store.recordEvent('sb-01', sorted('1-1', 'organic', start), start);
    await store.recordFill('sb-01', { organic: 40, recyclable: 10, non_recyclable: 20, ts: start }, start);
    await store.recordEvent('sb-01', sorted('1-2', 'recyclable', later(20)), later(20));
    await store.recordFill('sb-01', { organic: 60, recyclable: 10, non_recyclable: 20, ts: later(20) }, later(20));

    await store.setOnline('sb-01', true, later(29));
    assert.equal((await store.listEvents({ stationId: 'sb-01' })).length, 2, 'day 29: nothing is old enough');

    await store.setOnline('sb-01', false, later(31));
    assert.deepEqual((await store.listEvents({ stationId: 'sb-01' })).map((event) => event.eventId), ['1-2']);
    assert.deepEqual((await store.fillHistory('sb-01')).map((fill) => fill.organic), [60]);
    assert.equal((await store.stats('sb-01')).total, 1);

    // Everything expired: the Station is still listed, with the last level it reported.
    await store.setOnline('sb-01', true, later(60));
    assert.deepEqual(await store.listEvents({ stationId: 'sb-01' }), []);
    assert.deepEqual(await store.fillHistory('sb-01'), []);
    const station = await store.getStation('sb-01');
    assert.equal(station.fill.organic, 60);
    assert.equal(station.online, true);

    // An expired eventId is forgotten too: a very late repeat is stored as new, not lost.
    assert.equal(await store.recordEvent('sb-01', sorted('1-1', 'organic', later(61)), later(61)), true);
  });

  test('memory store: it is the receive time that counts, not the Station clock', async () => {
    const store = createMemoryStore({ retentionDays: 30 });
    // Buffered offline for a long time, or a Station clock that is wrong: delivered now, kept from now.
    await store.recordEvent('sb-01', sorted('2-1', 'organic', at('2020-01-01T00:00:00Z')), start);
    await store.setOnline('sb-01', true, later(29));
    assert.equal((await store.listEvents({ stationId: 'sb-01' })).length, 1);
    await store.setOnline('sb-01', false, later(30, 61));
    assert.equal((await store.listEvents({ stationId: 'sb-01' })).length, 0);
  });

  test('memory store: without RETENTION_DAYS nothing is deleted', async () => {
    const store = createMemoryStore();
    assert.equal(store.retentionDays, 0);
    await store.recordEvent('sb-01', sorted('3-1', 'organic', start), start);
    await store.setOnline('sb-01', true, later(3650));
    assert.equal((await store.listEvents({ stationId: 'sb-01' })).length, 1);
  });

  const mongoUri = process.env.MONGODB_URI_TEST;
  test('mongo store: a TTL index follows RETENTION_DAYS, and goes when it is turned off',
    { skip: mongoUri ? false : 'set MONGODB_URI_TEST to run against MongoDB' }, async () => {
      const dbName = `smartbin_retention_${process.pid}`;
      const open = (retentionDays) => createMongoStore({ uri: mongoUri, dbName, retentionDays });
      let store = await open(0);
      try {
        await store.dropAll();
        await store.close();

        store = await open(0);
        assert.deepEqual(await store.retentionIndexes(), { events: null, fills: null });
        await store.recordEvent('sb-01', sorted('1-1', 'organic', start), start);
        await store.close();

        store = await open(30);
        assert.equal(store.retentionDays, 30);
        assert.deepEqual(await store.retentionIndexes(), { events: 30 * 86400, fills: 30 * 86400 });
        await store.close();

        store = await open(90); // changed in .env: the existing index is updated, not duplicated
        assert.deepEqual(await store.retentionIndexes(), { events: 90 * 86400, fills: 90 * 86400 });
        await store.close();

        store = await open(90); // unchanged: starting again is not an error
        assert.deepEqual(await store.retentionIndexes(), { events: 90 * 86400, fills: 90 * 86400 });
        await store.close();

        store = await open(0); // turned off: nothing more is deleted
        assert.deepEqual(await store.retentionIndexes(), { events: null, fills: null });
        assert.equal((await store.getStation('sb-01')).stationId, 'sb-01');
      } finally {
        await store.dropAll();
        await store.close();
      }
    });

  // MongoDB's TTL monitor runs about once a minute, so this one waits. Opt in with RETENTION_WAIT=1.
  test('mongo store: MongoDB really deletes what is older',
    { skip: mongoUri && process.env.RETENTION_WAIT ? false : 'set MONGODB_URI_TEST and RETENTION_WAIT=1 (takes up to 2 minutes)', timeout: 150000 },
    async () => {
      const store = await createMongoStore({ uri: mongoUri, dbName: `smartbin_ttl_${process.pid}`, retentionDays: 30 });
      try {
        const now = new Date();
        const old = new Date(now.getTime() - 31 * day);
        await store.recordEvent('sb-01', sorted('old', 'organic', old), old);
        await store.recordFill('sb-01', { organic: 10, recyclable: 10, non_recyclable: 10, ts: old }, old);
        await store.recordEvent('sb-01', sorted('new', 'organic', now), now);
        await store.recordFill('sb-01', { organic: 55, recyclable: 10, non_recyclable: 10, ts: now }, now);
        const ids = async () => (await store.listEvents({ stationId: 'sb-01' })).map((event) => event.eventId);
        const deadline = Date.now() + 130000;
        while ((await ids()).length > 1 && Date.now() < deadline) await new Promise((resolve) => setTimeout(resolve, 3000));
        assert.deepEqual(await ids(), ['new']);
        assert.deepEqual((await store.fillHistory('sb-01')).map((fill) => fill.organic), [55]);
        assert.equal((await store.getStation('sb-01')).fill.organic, 55);
      } finally {
        await store.dropAll();
        await store.close();
      }
    });
});

const uri = process.env.MONGODB_URI_TEST;
suite('mongo store', async () => {
  const store = await createMongoStore({ uri, dbName: `smartbin_test_${process.pid}` });
  await store.dropAll();
  // dropAll removed the indexes too: reopen so they exist for the suite.
  await store.close();
  return createMongoStore({ uri, dbName: `smartbin_test_${process.pid}` });
}, { skip: uri ? false : 'set MONGODB_URI_TEST to run against MongoDB' });
