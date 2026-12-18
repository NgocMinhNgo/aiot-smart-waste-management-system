// HTTP API for the web dashboard. Read-only: Stations report over MQTT, nothing is written here.
import express from 'express';
import { existsSync } from 'node:fs';
import { createAuth } from './auth.js';
import { FULL_THRESHOLD, LABELS, OUTCOMES, fullCompartments, isStationId } from './contract.js';

const MAX_STREAMS = 100;
const MAX_EVENTS = 1000; // Sort events in one answer

class BadRequest extends Error {}

function integer(query, name, fallback, min, max) {
  const raw = query[name];
  if (raw === undefined) return fallback;
  if (typeof raw !== 'string' || !/^\d{1,6}$/.test(raw) || Number(raw) < min || Number(raw) > max) {
    throw new BadRequest(`${name} must be an integer from ${min} to ${max}`);
  }
  return Number(raw);
}

function choice(query, name, allowed) {
  const raw = query[name];
  if (raw === undefined) return undefined;
  if (!allowed.includes(raw)) throw new BadRequest(`${name} must be one of: ${allowed.join(', ')}`);
  return raw;
}

function instant(query, name) {
  const raw = query[name];
  if (raw === undefined) return undefined;
  const value = typeof raw === 'string' ? new Date(raw) : new Date(NaN);
  if (Number.isNaN(value.getTime())) throw new BadRequest(`${name} must be an ISO 8601 time`);
  return value;
}

const presentStation = (station) => ({ ...station, full: fullCompartments(station.fill) });

export function createApp({
  store, bus, ingest, mqttStatus = () => ({ connected: false }), webRoot, corsOrigin, auth = createAuth(),
}) {
  const app = express();
  app.disable('x-powered-by');
  // Behind the nginx of Docker Compose the caller's address arrives in X-Forwarded-For.
  app.set('trust proxy', 'loopback, uniquelocal');
  const streams = new Set();

  if (corsOrigin) {
    app.use('/api', (req, res, next) => {
      res.set('Access-Control-Allow-Origin', corsOrigin);
      res.set('Vary', 'Origin');
      if (req.method === 'OPTIONS') return res.sendStatus(204);
      return next();
    });
  }

  app.get('/api/health', async (req, res) => {
    let database = 'ok';
    try {
      await store.ping();
    } catch {
      database = 'down';
    }
    const mqtt = mqttStatus();
    const status = database === 'ok' && mqtt.connected ? 'ok' : 'degraded';
    res.status(database === 'ok' ? 200 : 503);
    // Open to everyone so Docker can probe it; the details are for signed-in users.
    if (!auth.isAuthenticated(req)) return res.json({ status });
    return res.json({
      status, database, store: store.kind, mqtt, counters: ingest.counters,
      labels: LABELS, fullThreshold: FULL_THRESHOLD, streams: streams.size,
      retentionDays: store.retentionDays, // 0: everything is kept
    });
  });

  app.get('/api/session', auth.session);
  app.post('/api/login', express.json({ limit: '1kb' }), auth.login);
  app.post('/api/logout', auth.logout);
  app.use('/api', auth.guard);

  app.get('/api/stations', async (_req, res) => {
    res.json((await store.listStations()).map(presentStation));
  });

  app.param('stationId', (req, _res, next, stationId) => {
    next(isStationId(stationId) ? undefined : new BadRequest('invalid stationId'));
  });

  async function knownStation(req, res) {
    const station = await store.getStation(req.params.stationId);
    if (!station) res.status(404).json({ error: 'unknown Station' });
    return station;
  }

  app.get('/api/stations/:stationId', async (req, res) => {
    const station = await knownStation(req, res);
    if (station) res.json(presentStation(station));
  });

  function eventQuery(query) {
    return {
      limit: integer(query, 'limit', 50, 1, MAX_EVENTS),
      before: instant(query, 'before'),
      outcome: choice(query, 'outcome', OUTCOMES),
      label: choice(query, 'label', LABELS),
    };
  }

  app.get('/api/stations/:stationId/events', async (req, res) => {
    const filter = eventQuery(req.query);
    if (await knownStation(req, res)) res.json(await store.listEvents({ stationId: req.params.stationId, ...filter }));
  });

  app.get('/api/stations/:stationId/fill', async (req, res) => {
    const hours = integer(req.query, 'hours', 24, 1, 24 * 30);
    if (await knownStation(req, res)) {
      const since = new Date(Date.now() - hours * 3600e3);
      res.json(await store.fillHistory(req.params.stationId, { since, carryIn: true }));
    }
  });

  app.get('/api/stations/:stationId/stats', async (req, res) => {
    const days = integer(req.query, 'days', 7, 1, 90);
    if (await knownStation(req, res)) {
      const since = new Date(Date.now() - days * 86400e3);
      res.json({ days, since, ...(await store.stats(req.params.stationId, since)) });
    }
  });

  app.get('/api/events', async (req, res) => {
    res.json(await store.listEvents(eventQuery(req.query)));
  });

  // Server-sent events: `event` for a new Sort event, `station` when online state or Fill level changes.
  app.get('/api/stream', (req, res) => {
    if (streams.size >= MAX_STREAMS) return res.status(503).json({ error: 'too many live connections' });
    res.writeHead(200, {
      'Content-Type': 'text/event-stream', 'Cache-Control': 'no-cache, no-transform',
      Connection: 'keep-alive', 'X-Accel-Buffering': 'no',
    });
    res.write('retry: 3000\n\n');
    const forward = ({ type, data }) => res.write(`event: ${type}\ndata: ${JSON.stringify(data)}\n\n`);
    const heartbeat = setInterval(() => res.write(': keep-alive\n\n'), 20000);
    bus.on('message', forward);
    streams.add(res);
    req.on('close', () => {
      clearInterval(heartbeat);
      bus.off('message', forward);
      streams.delete(res);
    });
    return undefined;
  });

  app.use('/api', (_req, res) => res.status(404).json({ error: 'not found' }));

  if (webRoot && existsSync(webRoot)) {
    app.use(express.static(webRoot, { index: 'index.html', maxAge: 0 }));
  }

  // eslint-disable-next-line no-unused-vars
  app.use((error, _req, res, _next) => {
    if (error instanceof BadRequest) return res.status(400).json({ error: error.message });
    if (error?.type === 'entity.parse.failed' || error?.type === 'entity.too.large') {
      return res.status(400).json({ error: 'invalid request body' });
    }
    console.error('[api]', error);
    return res.status(500).json({ error: 'internal error' });
  });

  app.closeStreams = () => {
    for (const res of streams) res.end();
  };
  return app;
}
