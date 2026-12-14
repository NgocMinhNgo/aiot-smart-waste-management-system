// The whole page against a fake backend: REST answers from `db`, live messages pushed by hand.
import { act, cleanup, fireEvent, render, screen, waitFor, within } from '@testing-library/react';
import { afterEach, beforeEach, expect, test, vi } from 'vitest';
import App from './App.jsx';
import { Events } from './Events.jsx';

let db;
let stream;

class FakeEventSource {
  constructor(url) {
    this.url = url;
    this.listeners = {};
    stream = this;
  }
  addEventListener(type, listener) {
    this.listeners[type] = listener;
  }
  emit(type, data) {
    this.listeners[type]({ data: JSON.stringify(data) });
  }
  close() {
    this.closed = true;
  }
}

// Returns [status, body] for a request to the fake backend.
function answer(url, options = {}) {
  const { pathname, searchParams } = new URL(url, 'http://test');
  if (pathname === '/api/session') return [200, { required: db.password !== null, authenticated: db.signedIn }];
  if (pathname === '/api/login') {
    if (db.blocked) return [429, { error: 'too many attempts' }];
    if (JSON.parse(options.body).password !== db.password) return [401, { error: 'wrong password' }];
    db.signedIn = true;
    return [204, null];
  }
  if (pathname === '/api/logout') {
    db.signedIn = false;
    return [204, null];
  }
  if (!db.signedIn) return [401, { error: 'login required' }];
  if (pathname === '/api/health') return [200, { fullThreshold: 90 }];
  if (pathname === '/api/stations') return [200, db.stations];
  const [, id, what] = pathname.match(/^\/api\/stations\/([^/]+)(?:\/(\w+))?$/) ?? [];
  const station = db.stations.find((item) => item.stationId === id);
  if (!station) return [404, { error: 'unknown Station' }];
  if (!what) return [200, station];
  if (what === 'stats') return [200, { ...db.stats, days: Number(searchParams.get('days')) }];
  if (what === 'fill') return [200, id === 'sb-01' ? db.history : []];
  const outcome = searchParams.get('outcome');
  return [200, db.events
    .filter((event) => event.stationId === id && (!outcome || event.outcome === outcome))
    .slice(0, Number(searchParams.get('limit')))];
}

const sorted = (eventId, label, minute) => ({
  stationId: 'sb-01', eventId, label, confidence: 0.87, outcome: 'sorted', reason: null,
  ts: new Date(2026, 11, 14, 10, minute).toISOString(), tsSource: 'station',
});

beforeEach(() => {
  db = {
    password: null, // null: the backend asks for no password
    signedIn: true,
    blocked: false,
    history: [
      { organic: 30, recyclable: null, non_recyclable: 80, ts: new Date(Date.now() - 3 * 3600e3).toISOString() },
      { organic: 42, recyclable: null, non_recyclable: 91, ts: new Date(Date.now() - 1 * 3600e3).toISOString() },
    ],
    stations: [
      { stationId: 'sb-01', online: true, fill: { organic: 42, recyclable: null, non_recyclable: 91 } },
    ],
    stats: { total: 12, sorted: 9, rejected: 3, rejectedByReason: { full: 2, no_label: 1 } },
    events: [
      { ...sorted('17-3', 'non_recyclable', 3), outcome: 'rejected', reason: 'full' },
      { ...sorted('17-2', null, 2), confidence: null, outcome: 'rejected', reason: 'no_label', tsSource: 'backend' },
      sorted('17-1', 'organic', 1),
    ],
  };
  vi.stubGlobal('EventSource', FakeEventSource);
  vi.stubGlobal('fetch', vi.fn(async (url, options) => {
    const [status, body] = answer(String(url), options);
    return { ok: status >= 200 && status < 300, status, json: async () => body };
  }));
  window.history.replaceState(null, '', '/');
});

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
});

const dataRows = () => screen.getAllByRole('row').slice(1); // without the header row

test('shows the Station: online, Fill levels, numbers and recent Sort events', async () => {
  render(<App />);
  expect(await screen.findByText('Trực tuyến')).toBeTruthy();
  expect(screen.getByText('sb-01')).toBeTruthy();

  expect(screen.getByRole('meter', { name: 'Hữu cơ' }).getAttribute('aria-valuenow')).toBe('42');
  expect(screen.getByRole('meter', { name: 'Tồn dư' }).getAttribute('aria-valuenow')).toBe('91');
  expect(screen.getByRole('meter', { name: 'Tái chế' }).hasAttribute('aria-valuenow')).toBe(false); // no reading
  const full = screen.getAllByText('Đầy');
  expect(full).toHaveLength(1); // only the Compartment at 90 % or more
  expect(full[0].closest('.bin').textContent).toContain('Tồn dư');
  // Each bin wears the face of its level: 42 % happy, no reading asleep, 91 % stuffed.
  const mood = (name) => screen.getByRole('meter', { name }).querySelector('svg').getAttribute('data-mood');
  expect([mood('Hữu cơ'), mood('Tái chế'), mood('Tồn dư')]).toEqual(['happy', 'asleep', 'full']);

  expect(document.querySelector('.numbers').textContent).toBe('Tổng12Đã phân loại9Ngăn đầy2Không nhận diện1');

  const rows = dataRows();
  expect(rows).toHaveLength(3);
  expect(within(rows[0]).getAllByRole('cell').map((cell) => cell.textContent).slice(1)).toEqual(['Tồn dư', '87%', 'Ngăn đầy']);
  expect(within(rows[1]).getAllByRole('cell').map((cell) => cell.textContent).slice(1)).toEqual(['—', '—', 'Không nhận diện']);
  expect(within(rows[2]).getAllByRole('cell').map((cell) => cell.textContent).slice(1)).toEqual(['Hữu cơ', '87%', '']);
  expect(rows[2].getAttribute('title')).toBe('17-1'); // the eventId stays one hover away
});

test('the result filter and the period ask the backend again', async () => {
  render(<App />);
  await screen.findByText('Trực tuyến');
  fireEvent.click(screen.getByRole('button', { name: 'Từ chối' }));
  await waitFor(() => expect(dataRows()).toHaveLength(2));
  expect(fetch.mock.calls.some(([url]) => String(url).includes('/events?limit=50&outcome=rejected'))).toBe(true);
  expect(screen.getByRole('button', { name: 'Từ chối' }).getAttribute('aria-pressed')).toBe('true');

  fireEvent.click(screen.getByRole('button', { name: '30 ngày' }));
  await waitFor(() => expect(fetch.mock.calls.some(([url]) => String(url).endsWith('/stats?days=30'))).toBe(true));
});

test('a live Sort event appears on top, once', async () => {
  render(<App />);
  await screen.findByText('Trực tuyến');
  const fresh = sorted('17-4', 'recyclable', 4);
  db.events.unshift(fresh);
  act(() => stream.emit('event', fresh));
  expect(dataRows()).toHaveLength(4);
  expect(dataRows()[0].getAttribute('title')).toBe('17-4');
  act(() => stream.emit('event', fresh)); // QoS 1 may deliver twice; the backend already ignores it
  expect(dataRows()).toHaveLength(4);
});

test('a live event that does not match the filter stays out', async () => {
  render(<App />);
  await screen.findByText('Trực tuyến');
  fireEvent.click(screen.getByRole('button', { name: 'Từ chối' }));
  await waitFor(() => expect(dataRows()).toHaveLength(2));
  const fresh = sorted('17-4', 'recyclable', 4);
  db.events.unshift(fresh);
  act(() => stream.emit('event', fresh));
  expect(dataRows()).toHaveLength(2);
});

test('a live Station update changes the online state and the Fill level', async () => {
  render(<App />);
  await screen.findByText('Trực tuyến');
  db.stations[0] = { stationId: 'sb-01', online: false, fill: { organic: 95, recyclable: 10, non_recyclable: 91 } };
  act(() => stream.emit('station', db.stations[0]));
  expect(screen.getByText('Mất kết nối')).toBeTruthy();
  expect(screen.getAllByText('Đầy')).toHaveLength(2);
  // Offline bins doze but keep their last level; a Full one still says so.
  const mood = (name) => screen.getByRole('meter', { name }).querySelector('svg').getAttribute('data-mood');
  expect([mood('Hữu cơ'), mood('Tái chế'), mood('Tồn dư')]).toEqual(['full', 'asleep', 'full']);
  expect(screen.getByRole('meter', { name: 'Tái chế' }).getAttribute('aria-valuenow')).toBe('10');
});

test('with several Stations one can be picked, and the address remembers it', async () => {
  db.stations.push({ stationId: 'sb-02', online: false, fill: null });
  render(<App />);
  await screen.findByText('Trực tuyến');
  fireEvent.change(screen.getByRole('combobox', { name: 'Trạm' }), { target: { value: 'sb-02' } });
  expect(await screen.findByText('Mất kết nối')).toBeTruthy();
  expect(window.location.search).toBe('?station=sb-02');
  expect(screen.getAllByText('—').length).toBeGreaterThanOrEqual(3); // no Fill level yet
  expect(screen.getByText('Chưa có lượt nào.')).toBeTruthy();
});

test('says so when there is no Station yet', async () => {
  db.stations = [];
  render(<App />);
  expect(await screen.findByText('Chưa có trạm nào.')).toBeTruthy();
});

test('says so when the backend cannot be reached, and recovers', async () => {
  render(<App />);
  await screen.findByText('Trực tuyến');
  fetch.mockRejectedValue(new Error('offline'));
  fireEvent.click(screen.getByRole('button', { name: '30 ngày' })); // any reload now fails
  expect((await screen.findByRole('alert')).textContent).toBe('Mất kết nối máy chủ');
  fetch.mockImplementation(async (url, options) => {
    const [status, body] = answer(String(url), options);
    return { ok: status >= 200 && status < 300, status, json: async () => body };
  });
  act(() => stream.onopen()); // the stream is back: load again
  await waitFor(() => expect(screen.queryByRole('alert')).toBeNull());
  expect(screen.getByText('Trực tuyến')).toBeTruthy();
});

test('text from the backend is never treated as HTML', async () => {
  db.events[0] = { ...db.events[0], reason: '<img src=x onerror=alert(1)>' };
  render(<App />);
  await screen.findByText('Trực tuyến');
  // The only image on the page is the logo: the text did not become an <img>.
  expect([...document.querySelectorAll('img')].map((image) => image.className)).toEqual(['logo']);
  expect(screen.getByText('<img src=x onerror=alert(1)>')).toBeTruthy();
});

test('the history chart names its lines and offers the same numbers as a table', async () => {
  render(<App />);
  await screen.findByText('Trực tuyến');
  const chart = screen.getByRole('heading', { name: 'Mức đầy' }).closest('section');
  expect([...chart.querySelectorAll('.legend li')].map((item) => item.textContent)).toEqual(['Hữu cơ', 'Tái chế', 'Tồn dư']);
  expect(chart.querySelectorAll('path.line')).toHaveLength(3);
  expect(chart.querySelector('path.line[data-kind="organic"]').getAttribute('d')).toMatch(/^M[\d.]+ [\d.]+ H[\d.]+ V[\d.]+ H[\d.]+$/);
  expect(chart.querySelector('path.line[data-kind="recyclable"]').getAttribute('d')).toBe(''); // never had a reading
  expect(chart.textContent).toContain('Đầy 90');

  fireEvent.click(within(chart).getByRole('button', { name: 'Bảng' }));
  const cells = within(chart).getAllByRole('row').slice(1).map((row) => within(row).getAllByRole('cell').slice(1).map((cell) => cell.textContent));
  expect(cells).toEqual([['42%', '—', '91%'], ['30%', '—', '80%']]); // newest first
  expect(chart.querySelector('svg')).toBeNull();
});

test('asks for the password when the backend wants one', async () => {
  db.password = 'open sesame';
  db.signedIn = false;
  render(<App />);
  const field = await screen.findByLabelText('Mật khẩu');
  expect(screen.queryByText('Trực tuyến')).toBeNull();
  expect(screen.getByRole('button', { name: 'Vào' }).disabled).toBe(true); // nothing typed yet

  fireEvent.change(field, { target: { value: 'guess' } });
  fireEvent.click(screen.getByRole('button', { name: 'Vào' }));
  expect((await screen.findByRole('alert')).textContent).toBe('Sai mật khẩu');
  expect(field.value).toBe('');

  db.blocked = true;
  fireEvent.change(field, { target: { value: 'open sesame' } });
  fireEvent.click(screen.getByRole('button', { name: 'Vào' }));
  await waitFor(() => expect(screen.getByRole('alert').textContent).toBe('Thử lại sau ít phút'));

  db.blocked = false;
  fireEvent.change(field, { target: { value: 'open sesame' } });
  fireEvent.click(screen.getByRole('button', { name: 'Vào' }));
  expect(await screen.findByText('Trực tuyến')).toBeTruthy();
  expect(screen.queryByLabelText('Mật khẩu')).toBeNull();

  fireEvent.click(screen.getByRole('button', { name: 'Thoát' }));
  expect(await screen.findByLabelText('Mật khẩu')).toBeTruthy();
  expect(screen.queryByText('Trực tuyến')).toBeNull();
  expect(stream.closed).toBe(true); // no live stream without a session
});

test('goes back to the password when the session runs out', async () => {
  db.password = 'open sesame';
  render(<App />);
  await screen.findByText('Trực tuyến');
  expect(screen.getByRole('button', { name: 'Thoát' })).toBeTruthy();
  db.signedIn = false; // expired, or the backend restarted
  fireEvent.click(screen.getByRole('button', { name: '24 giờ' }));
  expect(await screen.findByLabelText('Mật khẩu')).toBeTruthy();
});

test('shows no sign-out when there is no password to begin with', async () => {
  render(<App />);
  await screen.findByText('Trực tuyến');
  expect(screen.queryByRole('button', { name: 'Thoát' })).toBeNull();
});

// Newest first: 18-<count> down to 18-1.
const many = (count) => Array.from({ length: count }, (_, index) => sorted(`18-${count - index}`, 'organic', count - index));

test('"Xem thêm" asks for a longer list until there is nothing older', async () => {
  db.events = many(120);
  render(<App />);
  await screen.findByText('Trực tuyến');
  expect(dataRows()).toHaveLength(50);

  fireEvent.click(screen.getByRole('button', { name: 'Xem thêm' }));
  await waitFor(() => expect(dataRows()).toHaveLength(100));
  expect(fetch.mock.calls.some(([url]) => String(url).endsWith('/events?limit=100'))).toBe(true);
  expect(dataRows()[99].getAttribute('title')).toBe('18-21');

  // A live Sort event goes on top and the longer list stays.
  const fresh = sorted('18-121', 'recyclable', 121);
  db.events.unshift(fresh);
  act(() => stream.emit('event', fresh));
  expect(dataRows()).toHaveLength(100);
  expect(dataRows()[0].getAttribute('title')).toBe('18-121');

  fireEvent.click(screen.getByRole('button', { name: 'Xem thêm' }));
  await waitFor(() => expect(dataRows()).toHaveLength(121));
  expect(dataRows()[120].getAttribute('title')).toBe('18-1');
  // The answer came back shorter than asked: that is everything.
  await waitFor(() => expect(screen.queryByRole('button', { name: 'Xem thêm' })).toBeNull());
});

test('no "Xem thêm" when everything is already on the page', async () => {
  render(<App />);
  await screen.findByText('Trực tuyến');
  expect(dataRows()).toHaveLength(3);
  expect(screen.queryByRole('button', { name: 'Xem thêm' })).toBeNull();
});

test('changing the filter starts again from the newest rows', async () => {
  db.events = many(120);
  render(<App />);
  await screen.findByText('Trực tuyến');
  fireEvent.click(screen.getByRole('button', { name: 'Xem thêm' }));
  await waitFor(() => expect(dataRows()).toHaveLength(100));
  fireEvent.click(screen.getByRole('button', { name: 'Phân loại' }));
  await waitFor(() => expect(dataRows()).toHaveLength(50));
  expect(fetch.mock.calls.some(([url]) => String(url).endsWith('/events?limit=50&outcome=sorted'))).toBe(true);
  expect(fetch.mock.calls.some(([url]) => String(url).includes('limit=100&outcome'))).toBe(false);
});

test('the event list: the button waits while a longer list loads, and says when it stops', () => {
  const rows = many(3);
  const view = render(<Events events={rows} outcome="" onOutcome={() => {}} canMore busy onMore={() => {}} />);
  expect(screen.getByRole('button', { name: 'Xem thêm' }).disabled).toBe(true);
  view.rerender(<Events events={rows} outcome="" onOutcome={() => {}} capped />);
  expect(screen.queryByRole('button', { name: 'Xem thêm' })).toBeNull();
  expect(screen.getByText('3 lượt gần nhất')).toBeTruthy();
});
