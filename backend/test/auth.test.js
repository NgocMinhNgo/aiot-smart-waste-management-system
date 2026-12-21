// Dashboard login (src/auth.js). The password below exists only in this test.
import assert from 'node:assert/strict';
import { EventEmitter } from 'node:events';
import { after, before, describe, test } from 'node:test';
import { createApp } from '../src/app.js';
import { createAuth } from '../src/auth.js';
import { createIngest } from '../src/ingest.js';
import { createMemoryStore } from '../src/store/memory.js';

const PASSWORD = 'test-only pässword #1';
const quiet = { info() {}, warn() {}, error() {} };

async function serve(auth) {
  const store = createMemoryStore();
  const bus = new EventEmitter();
  const ingest = createIngest({ store, bus, log: quiet });
  await ingest.handle('smartbin/sb-01/online', Buffer.from('true'));
  const app = createApp({ store, bus, ingest, mqttStatus: () => ({ connected: true }), webRoot: '', auth });
  const server = app.listen(0, '127.0.0.1');
  await new Promise((resolve) => server.once('listening', resolve));
  const base = `http://127.0.0.1:${server.address().port}`;
  return {
    get: (path, cookie) => fetch(base + path, { headers: cookie ? { Cookie: cookie } : {} }),
    post: (path, body, cookie) => fetch(base + path, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', ...(cookie ? { Cookie: cookie } : {}) },
      body: typeof body === 'string' ? body : JSON.stringify(body),
    }),
    close: () => {
      app.closeStreams();
      server.closeAllConnections();
      return new Promise((resolve) => server.close(resolve));
    },
  };
}

// "name=value; Path=/; ..." -> "name=value"
const cookieOf = (response) => response.headers.get('set-cookie').split(';')[0];

describe('without DASHBOARD_PASSWORD the API is open', () => {
  let api;
  before(async () => { api = await serve(createAuth()); });
  after(() => api.close());

  test('no login is asked for', async () => {
    assert.deepEqual(await (await api.get('/api/session')).json(), { required: false, authenticated: true });
    assert.equal((await api.get('/api/stations')).status, 200);
    assert.equal((await api.post('/api/login', { password: 'anything' })).status, 204);
  });
});

describe('with DASHBOARD_PASSWORD', () => {
  let api;
  let clock = Date.parse('2026-12-14T08:00:00Z');
  const logged = [];
  before(async () => {
    api = await serve(createAuth({ password: PASSWORD, now: () => clock, log: (line) => logged.push(line) }));
  });
  after(() => api.close());

  test('everything but health, session and login needs a session', async () => {
    assert.deepEqual(await (await api.get('/api/session')).json(), { required: true, authenticated: false });
    for (const path of ['/api/stations', '/api/stations/sb-01', '/api/stations/sb-01/events',
      '/api/stations/sb-01/stats', '/api/stations/sb-01/fill', '/api/events', '/api/stream', '/api/nope']) {
      const response = await api.get(path);
      assert.equal(response.status, 401, path);
      assert.deepEqual(await response.json(), { error: 'login required' });
    }
  });

  test('health stays reachable for Docker, without details', async () => {
    const response = await api.get('/api/health');
    assert.equal(response.status, 200);
    assert.deepEqual(await response.json(), { status: 'ok' });
  });

  test('a wrong or missing password is refused', async () => {
    for (const body of [{ password: 'wrong' }, { password: '' }, { password: 42 }, {}, { password: PASSWORD + ' ' }]) {
      const response = await api.post('/api/login', body);
      assert.equal(response.status, 401, JSON.stringify(body));
      assert.equal(response.headers.get('set-cookie'), null);
    }
    assert.equal((await api.post('/api/login', '{not json')).status, 400);
    assert.equal((await api.post('/api/login', JSON.stringify({ password: 'x'.repeat(5000) }))).status, 400);
  });

  test('the right password opens a session kept in an HttpOnly cookie', async () => {
    const login = await api.post('/api/login', { password: PASSWORD });
    assert.equal(login.status, 204);
    const header = login.headers.get('set-cookie');
    assert.match(header, /^smartbin_session=\d+\.[\w-]+; Path=\/; Max-Age=604800; HttpOnly; SameSite=Strict$/);
    const cookie = cookieOf(login);

    assert.deepEqual(await (await api.get('/api/session', cookie)).json(), { required: true, authenticated: true });
    const stations = await api.get('/api/stations', cookie);
    assert.equal(stations.status, 200);
    assert.equal((await stations.json())[0].stationId, 'sb-01');
    assert.equal((await (await api.get('/api/health', cookie)).json()).fullThreshold, 90);
    const stream = await api.get('/api/stream', cookie);
    assert.equal(stream.headers.get('content-type'), 'text/event-stream');
    await stream.body.cancel();
  });

  test('a changed, foreign or expired cookie is refused', async () => {
    const cookie = cookieOf(await api.post('/api/login', { password: PASSWORD }));
    const [name, value] = cookie.split('=');
    const [expires, mac] = value.split('.');
    assert.equal((await api.get('/api/stations', cookie)).status, 200);
    // Pushing the expiry out without the key does not work.
    assert.equal((await api.get('/api/stations', `${name}=${Number(expires) + 3600}.${mac}`)).status, 401);
    assert.equal((await api.get('/api/stations', `${name}=${expires}.${mac.slice(0, -2)}AA`)).status, 401);
    assert.equal((await api.get('/api/stations', `${name}=${expires}.`)).status, 401);
    assert.equal((await api.get('/api/stations', `${name}=garbage`)).status, 401);
    assert.equal((await api.get('/api/stations', 'other=1')).status, 401);

    clock += 7 * 24 * 3600 * 1000 - 1000;
    assert.equal((await api.get('/api/stations', cookie)).status, 200, 'still inside seven days');
    clock += 2000;
    assert.equal((await api.get('/api/stations', cookie)).status, 401, 'expired');
  });

  test('logout clears the cookie', async () => {
    const response = await api.post('/api/logout', {});
    assert.equal(response.status, 204);
    assert.match(response.headers.get('set-cookie'), /^smartbin_session=; Path=\/; Max-Age=0;/);
  });

  test('repeated wrong passwords are slowed down, then allowed again', async () => {
    logged.length = 0;
    for (let attempt = 0; attempt < 8; attempt += 1) {
      assert.equal((await api.post('/api/login', { password: `guess-${attempt}` })).status, 401);
    }
    const blocked = await api.post('/api/login', { password: 'guess-9' });
    assert.equal(blocked.status, 429);
    assert.ok(Number(blocked.headers.get('retry-after')) > 0);
    assert.equal((await api.post('/api/login', { password: PASSWORD })).status, 429, 'even the right one has to wait');
    // Each failure and each refusal leaves a line for whoever looks at the backend log.
    assert.equal(logged.filter((line) => line.startsWith('[auth] wrong dashboard password from ')).length, 8);
    assert.equal(logged.filter((line) => line.startsWith('[auth] login refused: ')).length, 2);
    assert.ok(logged.every((line) => !line.includes(PASSWORD)), 'never the password itself');
    clock += 5 * 60 * 1000 + 1;
    assert.equal((await api.post('/api/login', { password: PASSWORD })).status, 204);
  });
});

describe('session keys', () => {
  test('a restart signs everybody out unless SESSION_SECRET is set', async () => {
    const first = await serve(createAuth({ password: PASSWORD }));
    const second = await serve(createAuth({ password: PASSWORD }));
    const kept = [await serve(createAuth({ password: PASSWORD, secret: 'same' })),
      await serve(createAuth({ password: PASSWORD, secret: 'same' }))];
    try {
      const cookie = cookieOf(await first.post('/api/login', { password: PASSWORD }));
      assert.equal((await second.get('/api/stations', cookie)).status, 401);
      const lasting = cookieOf(await kept[0].post('/api/login', { password: PASSWORD }));
      assert.equal((await kept[1].get('/api/stations', lasting)).status, 200);
    } finally {
      await Promise.all([first, second, ...kept].map((api) => api.close()));
    }
  });
});
