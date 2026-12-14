// MongoDB store. Collections:
//   stations  one document per Station: online state and latest Fill level
//   events    one document per Sort event, unique on (stationId, eventId)
//   fills     every distinct Fill level message, for the history chart
import { MongoClient } from 'mongodb';
import { LABELS } from '../contract.js';

const DUPLICATE_KEY = 11000;
const RETENTION_INDEX = 'retention';
const noId = { projection: { _id: 0 } };

export async function createMongoStore({ uri, dbName, username = '', password = '', retentionDays = 0 }) {
  const client = new MongoClient(uri, {
    serverSelectionTimeoutMS: 5000,
    // Passed as options, not inside the URI, so any character is allowed in the password.
    ...(username ? { auth: { username, password }, authSource: 'admin' } : {}),
  });
  await client.connect();
  const db = client.db(dbName);
  const stations = db.collection('stations');
  const events = db.collection('events');
  const fills = db.collection('fills');
  await Promise.all([
    stations.createIndex({ stationId: 1 }, { unique: true }),
    // The contract allows duplicates (QoS 1, offline buffer): this index is what ignores them.
    events.createIndex({ stationId: 1, eventId: 1 }, { unique: true }),
    events.createIndex({ stationId: 1, ts: -1 }),
    events.createIndex({ ts: -1 }),
    fills.createIndex({ stationId: 1, ts: -1 }),
  ]);

  // A TTL index: MongoDB deletes a document `retentionDays` after the backend received it,
  // about once a minute. 0 removes the index, so everything is kept. The stations collection
  // has no such index: a Station and its latest Fill level stay.
  async function applyRetention(collection) {
    const seconds = retentionDays * 86400;
    const existing = (await collection.indexes()).find((index) => index.name === RETENTION_INDEX);
    if (!seconds) {
      if (existing) await collection.dropIndex(RETENTION_INDEX);
    } else if (!existing) {
      await collection.createIndex({ receivedAt: 1 }, { name: RETENTION_INDEX, expireAfterSeconds: seconds });
    } else if (existing.expireAfterSeconds !== seconds) {
      await db.command({
        collMod: collection.collectionName, index: { name: RETENTION_INDEX, expireAfterSeconds: seconds },
      });
    }
  }
  await applyRetention(events);
  await applyRetention(fills);

  async function touch(stationId, receivedAt, set = {}) {
    await stations.updateOne(
      { stationId },
      {
        $setOnInsert: { firstSeenAt: receivedAt, ...('online' in set ? {} : { online: null, onlineChangedAt: null }), ...('fill' in set ? {} : { fill: null }) },
        $max: { lastSeenAt: receivedAt },
        ...(Object.keys(set).length ? { $set: set } : {}),
      },
      { upsert: true },
    );
  }

  return {
    kind: 'mongo',
    retentionDays,

    async recordEvent(stationId, event, receivedAt) {
      await touch(stationId, receivedAt);
      try {
        await events.insertOne({
          stationId, ...event, ts: event.ts ?? receivedAt, tsSource: event.ts ? 'station' : 'backend', receivedAt,
        });
        return true;
      } catch (error) {
        if (error?.code === DUPLICATE_KEY) return false;
        throw error;
      }
    },

    async recordFill(stationId, fill, receivedAt) {
      const reading = { ...fill, ts: fill.ts ?? receivedAt, tsSource: fill.ts ? 'station' : 'backend', receivedAt };
      const current = (await stations.findOne({ stationId }, noId))?.fill;
      const sameLevels = Boolean(current) && LABELS.every((label) => current[label] === fill[label]);
      const repeated = fill.ts
        ? sameLevels && current.ts.getTime() === reading.ts.getTime()
        : sameLevels && current.tsSource === 'backend';
      if (repeated) {
        await touch(stationId, receivedAt);
        return false;
      }
      await touch(stationId, receivedAt, { fill: reading });
      await fills.insertOne({ stationId, ...reading });
      return true;
    },

    async setOnline(stationId, online, receivedAt) {
      const current = await stations.findOne({ stationId }, noId);
      if (current && current.online === online) {
        await touch(stationId, receivedAt);
        return false;
      }
      await touch(stationId, receivedAt, { online, onlineChangedAt: receivedAt });
      return true;
    },

    listStations() {
      return stations.find({}, noId).sort({ stationId: 1 }).toArray();
    },

    getStation(stationId) {
      return stations.findOne({ stationId }, noId);
    },

    listEvents({ stationId, limit = 50, before, outcome, label } = {}) {
      const filter = {};
      if (stationId) filter.stationId = stationId;
      if (before) filter.ts = { $lt: before };
      if (outcome) filter.outcome = outcome;
      if (label) filter.label = label;
      return events.find(filter, noId).sort({ ts: -1, receivedAt: -1 }).limit(limit).toArray();
    },

    // Oldest first. With `carryIn`, the last reading before `since` comes first, so a
    // chart knows the level at the left edge of its window.
    async fillHistory(stationId, { since, limit = 500, carryIn = false } = {}) {
      const filter = { stationId };
      if (since) filter.ts = { $gte: since };
      const rows = await fills.find(filter, noId).sort({ ts: -1, receivedAt: -1 }).limit(limit).toArray();
      const before = carryIn && since
        ? await fills.find({ stationId, ts: { $lt: since } }, noId).sort({ ts: -1, receivedAt: -1 }).limit(1).toArray()
        : [];
      return [...before, ...rows.reverse()];
    },

    async stats(stationId, since) {
      const match = { stationId };
      if (since) match.ts = { $gte: since };
      const groups = await events.aggregate([
        { $match: match },
        { $group: { _id: { outcome: '$outcome', label: '$label', reason: '$reason' }, count: { $sum: 1 } } },
      ]).toArray();
      const result = {
        total: 0, sorted: 0, rejected: 0,
        sortedByLabel: Object.fromEntries(LABELS.map((label) => [label, 0])),
        rejectedByReason: { full: 0, no_label: 0 },
      };
      for (const { _id, count } of groups) {
        result.total += count;
        result[_id.outcome] += count;
        if (_id.outcome === 'sorted') result.sortedByLabel[_id.label] += count;
        else result.rejectedByReason[_id.reason] += count;
      }
      return result;
    },

    async ping() {
      await db.command({ ping: 1 });
    },

    async close() {
      await client.close();
    },

    // Tests only.
    async dropAll() {
      await db.dropDatabase();
    },

    async retentionIndexes() {
      const seconds = async (collection) =>
        (await collection.indexes()).find((index) => index.name === RETENTION_INDEX)?.expireAfterSeconds ?? null;
      return { events: await seconds(events), fills: await seconds(fills) };
    },
  };
}
