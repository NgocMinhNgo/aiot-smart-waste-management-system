// Backend REST API and live stream (backend/README.md).
import { EVENT_LIMIT } from './lib.js';

// `status` lets the page tell "sign in again" (401) from "server unreachable".
class ApiError extends Error {
  constructor(path, status) {
    super(`${path}: HTTP ${status}`);
    this.status = status;
  }
}

async function get(path) {
  const response = await fetch(`/api${path}`, { headers: { Accept: 'application/json' } });
  if (!response.ok) throw new ApiError(path, response.status);
  return response.json();
}

async function post(path, body) {
  const response = await fetch(`/api${path}`, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(body),
  });
  if (!response.ok) throw new ApiError(path, response.status);
}

const station = (id) => `/stations/${encodeURIComponent(id)}`;

export const api = {
  // { required, authenticated }: whether the backend asks for the dashboard password.
  session: () => get('/session'),
  login: (password) => post('/login', { password }),
  logout: () => post('/logout', {}),
  health: () => get('/health'),
  stations: () => get('/stations'),
  station: (id) => get(station(id)),
  stats: (id, days) => get(`${station(id)}/stats?days=${days}`),
  fill: (id, days) => get(`${station(id)}/fill?hours=${days * 24}`),
  events: (id, outcome, limit = EVENT_LIMIT) =>
    get(`${station(id)}/events?limit=${limit}${outcome ? `&outcome=${outcome}` : ''}`),
};

// Server-sent events. The browser reconnects by itself; `open` fires again each time.
export function openStream({ open, error, station: onStation, event: onEvent }) {
  const source = new EventSource('/api/stream');
  source.onopen = open;
  source.onerror = error;
  source.addEventListener('station', (message) => onStation(JSON.parse(message.data)));
  source.addEventListener('event', (message) => onEvent(JSON.parse(message.data)));
  return () => source.close();
}
