// Optional login for the dashboard API: one shared password (DASHBOARD_PASSWORD).
// Without it the API stays open, which suits a bench network only.
//
// A successful login sets a signed, HttpOnly session cookie. Nothing is stored on the
// server: the cookie carries its own expiry and an HMAC over it.
import { createHash, createHmac, randomBytes, timingSafeEqual } from 'node:crypto';

const COOKIE = 'smartbin_session';
const SESSION_SECONDS = 7 * 24 * 60 * 60;
const MAX_FAILURES = 8;
const FAILURE_WINDOW_MS = 5 * 60 * 1000;

const sha256 = (text) => createHash('sha256').update(text).digest();

function readCookie(req) {
  for (const part of (req.headers.cookie || '').split(';')) {
    const [name, ...rest] = part.trim().split('=');
    if (name === COOKIE) return rest.join('=');
  }
  return '';
}

// `log` receives security events (failed and blocked logins), so they leave a trail.
export function createAuth({ password = '', secret, now = () => Date.now(), log = (line) => console.warn(line) } = {}) {
  const enabled = password !== '';
  // A fresh key at every start: restarting the backend signs everybody out.
  // SESSION_SECRET keeps sessions across restarts when that matters.
  const key = secret ? sha256(`smartbin-session\0${secret}`) : randomBytes(32);
  const failures = new Map(); // client address -> { count, resetAt }

  const sign = (expires) => createHmac('sha256', key).update(String(expires)).digest();

  function sessionValid(req) {
    const [expiresText, mac] = readCookie(req).split('.');
    const expires = Number(expiresText);
    if (!Number.isInteger(expires) || !mac || expires * 1000 <= now()) return false;
    const given = Buffer.from(mac, 'base64url');
    const expected = sign(expires);
    return given.length === expected.length && timingSafeEqual(given, expected);
  }

  function setCookie(res, value, maxAge, secure) {
    res.append('Set-Cookie',
      `${COOKIE}=${value}; Path=/; Max-Age=${maxAge}; HttpOnly; SameSite=Strict${secure ? '; Secure' : ''}`);
  }

  // Compared as hashes, so the comparison takes the same time whatever was typed.
  const matches = (candidate) => typeof candidate === 'string' && timingSafeEqual(sha256(candidate), sha256(password));

  function blockedFor(address) {
    const entry = failures.get(address);
    if (!entry) return 0;
    if (entry.resetAt <= now()) {
      failures.delete(address);
      return 0;
    }
    return entry.count >= MAX_FAILURES ? Math.ceil((entry.resetAt - now()) / 1000) : 0;
  }

  function noteFailure(address) {
    const entry = failures.get(address);
    if (entry && entry.resetAt > now()) entry.count += 1;
    else failures.set(address, { count: 1, resetAt: now() + FAILURE_WINDOW_MS });
    if (failures.size > 10000) failures.clear(); // never grow without bound
  }

  return {
    enabled,

    isAuthenticated: (req) => !enabled || sessionValid(req),

    // GET /api/session
    session(req, res) {
      res.json({ required: enabled, authenticated: !enabled || sessionValid(req) });
    },

    // POST /api/login  { "password": "..." }
    login(req, res) {
      if (!enabled) return res.sendStatus(204);
      const address = req.ip || 'unknown';
      const wait = blockedFor(address);
      if (wait) {
        log(`[auth] login refused: ${address} is blocked for ${wait}s after repeated failures`);
        res.set('Retry-After', String(wait));
        return res.status(429).json({ error: 'too many attempts' });
      }
      if (!matches(req.body?.password)) {
        noteFailure(address);
        log(`[auth] wrong dashboard password from ${address}`);
        return res.status(401).json({ error: 'wrong password' });
      }
      failures.delete(address);
      const expires = Math.floor(now() / 1000) + SESSION_SECONDS;
      setCookie(res, `${expires}.${sign(expires).toString('base64url')}`, SESSION_SECONDS, req.secure);
      return res.sendStatus(204);
    },

    // POST /api/logout
    logout(req, res) {
      setCookie(res, '', 0, req.secure);
      res.sendStatus(204);
    },

    // Everything after this middleware needs a session.
    guard(req, res, next) {
      if (!enabled || sessionValid(req)) return next();
      return res.status(401).json({ error: 'login required' });
    },
  };
}
