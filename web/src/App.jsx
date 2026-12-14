import { useCallback, useEffect, useRef, useState } from 'react';
import { api, openStream } from './api.js';
import { BinBuddy } from './BinBuddy.jsx';
import { Bins } from './Bins.jsx';
import { Events } from './Events.jsx';
import { FillChart } from './FillChart.jsx';
import { EVENT_LIMIT, EVENT_MAX, mergeEvent } from './lib.js';
import { Login } from './Login.jsx';
import { Summary } from './Summary.jsx';
import { Tabs } from './Tabs.jsx';

const ONLINE = { true: ['on', 'Trực tuyến'], false: ['off', 'Mất kết nối'] };
const PERIODS = [
  [1, '24 giờ'],
  [7, '7 ngày'],
  [30, '30 ngày'],
];

function stationFromUrl() {
  return new URLSearchParams(window.location.search).get('station');
}

export default function App() {
  const [session, setSession] = useState(null); // null until the backend says whether it wants a password
  const [stations, setStations] = useState(null); // null until the first answer
  const [stationId, setStationId] = useState(stationFromUrl);
  const [days, setDays] = useState(7);
  const [outcome, setOutcome] = useState('');
  const [station, setStation] = useState(null);
  const [stats, setStats] = useState(null);
  const [history, setHistory] = useState([]);
  const [events, setEvents] = useState([]);
  const [limit, setLimit] = useState(EVENT_LIMIT); // rows of the event list asked for; "Xem thêm" raises it
  const [loadedLimit, setLoadedLimit] = useState(EVENT_LIMIT); // the limit the rows on screen came with
  const [fullAt, setFullAt] = useState(90);
  const [loadedAt, setLoadedAt] = useState(() => Date.now());
  const [down, setDown] = useState(false);
  const request = useRef(0);
  const signedIn = session?.authenticated === true;

  // Ask once; if the backend is not there yet, keep asking.
  useEffect(() => {
    if (session) return undefined;
    let cancelled = false;
    let timer;
    const ask = () => api.session().then(
      (answer) => {
        if (cancelled) return;
        setDown(false);
        setSession(answer);
      },
      () => {
        if (cancelled) return;
        setDown(true);
        timer = setTimeout(ask, 5000);
      },
    );
    ask();
    return () => {
      cancelled = true;
      clearTimeout(timer);
    };
  }, [session]);

  const load = useCallback(async () => {
    if (!signedIn) return;
    const ticket = ++request.current; // a newer load makes this one's answers stale
    try {
      const [health, list] = await Promise.all([api.health(), api.stations()]);
      if (ticket !== request.current) return;
      setFullAt(health.fullThreshold);
      setStations(list);
      setDown(false);
      const id = list.some((item) => item.stationId === stationId) ? stationId : (list[0]?.stationId ?? null);
      if (id !== stationId) {
        setStationId(id); // loads again with the right Station
        return;
      }
      if (!id) return;
      const [one, numbers, levels, recent] = await Promise.all([
        api.station(id), api.stats(id, days), api.fill(id, days), api.events(id, outcome, limit),
      ]);
      if (ticket !== request.current) return;
      setStation(one);
      setStats(numbers);
      setHistory(levels);
      setEvents(recent);
      setLoadedLimit(limit);
      setLoadedAt(Date.now());
    } catch (error) {
      if (ticket !== request.current) return;
      // The session ran out, or the backend restarted: back to the password.
      if (error.status === 401) setSession({ required: true, authenticated: false });
      else setDown(true);
    }
  }, [signedIn, stationId, days, outcome, limit]);

  useEffect(() => {
    load();
    const timer = setInterval(load, 60000); // the statistics window moves even when nothing arrives
    return () => clearInterval(timer);
  }, [load]);

  // The stream stays open across filter changes, so its handlers read the current view from a ref.
  const view = useRef({ load, stationId, outcome, limit });
  useEffect(() => {
    view.current = { load, stationId, outcome, limit };
  });
  useEffect(() => {
    if (!signedIn) return undefined;
    let timer;
    // A reconnecting Station sends its whole buffer at once: reload once, not per message.
    const reloadSoon = () => {
      clearTimeout(timer);
      timer = setTimeout(() => view.current.load(), 400);
    };
    const close = openStream({
      open: reloadSoon,
      error: () => setDown(true),
      station: (update) => {
        if (update.stationId === view.current.stationId) setStation(update);
        reloadSoon(); // a new Fill level also belongs in the history chart
      },
      event: (event) => {
        const { stationId: current, outcome: filter, limit: rows } = view.current;
        if (event.stationId === current && (!filter || filter === event.outcome)) {
          setEvents((known) => mergeEvent(known, event, rows));
        }
        reloadSoon();
      },
    });
    return () => {
      clearTimeout(timer);
      close();
    };
  }, [signedIn]);

  function pickStation(id) {
    setStationId(id);
    setLimit(EVENT_LIMIT);
    const url = new URL(window.location.href);
    url.searchParams.set('station', id);
    window.history.replaceState(null, '', url);
  }

  async function signOut() {
    await api.logout().catch(() => {});
    setStations(null);
    setStation(null);
    setSession({ required: true, authenticated: false });
  }

  const [onlineState, onlineText] = ONLINE[station?.online] ?? ['unknown', 'Chưa rõ'];
  const ready = signedIn && station?.stationId === stationId;
  // A full answer means older Sort events may exist. Asking again with a higher limit keeps
  // the whole list one consistent answer from the backend, live updates included.
  const full = events.length >= loadedLimit;

  return (
    <div className="page">
      <header>
        <div className="brand">
          <img className="logo" src="/logo.svg" alt="" width="46" height="46" />
          <h1>
            Smart<span>Bin</span>
          </h1>
        </div>
        {signedIn && (
          <div className="head">
            {stations?.length > 1 && (
              <select aria-label="Trạm" value={stationId ?? ''} onChange={(change) => pickStation(change.target.value)}>
                {stations.map((item) => (
                  <option key={item.stationId}>{item.stationId}</option>
                ))}
              </select>
            )}
            {stations?.length === 1 && <span className="pill">{stationId}</span>}
            {ready && (
              <span className="pill online" data-state={onlineState}>
                <i aria-hidden="true" />
                {onlineText}
              </span>
            )}
            {session.required && (
              <button type="button" className="ghost" onClick={signOut}>
                Thoát
              </button>
            )}
          </div>
        )}
      </header>

      {down && (
        <p className="alert" role="alert">
          Mất kết nối máy chủ
        </p>
      )}
      {((session === null && !down) || (signedIn && stations === null && !down)) && (
        <div className="quiet">
          <BinBuddy kind="recyclable" level={null} mood="asleep" />
          <p>Đang tải…</p>
        </div>
      )}
      {session && !signedIn && <Login onDone={() => setSession({ required: true, authenticated: true })} />}
      {signedIn && stations?.length === 0 && (
        <div className="quiet">
          <BinBuddy kind="organic" level={null} mood="asleep" />
          <p>Chưa có trạm nào.</p>
        </div>
      )}

      {ready && (
        <>
          <Bins fill={station.fill} fullAt={fullAt} offline={station.online === false} />
          {/* One period for everything below it: the numbers and the chart always agree. */}
          <Tabs label="Khoảng thời gian" options={PERIODS} value={days} onChange={setDays} />
          <Summary stats={stats} />
          <FillChart history={history} days={days} fullAt={fullAt} now={loadedAt} />
          <Events
            events={events}
            outcome={outcome}
            onOutcome={(value) => {
              setOutcome(value);
              setLimit(EVENT_LIMIT);
            }}
            canMore={full && loadedLimit < EVENT_MAX}
            capped={full && loadedLimit >= EVENT_MAX}
            busy={limit !== loadedLimit}
            onMore={() => setLimit(Math.min(loadedLimit + EVENT_LIMIT, EVENT_MAX))}
          />
        </>
      )}
    </div>
  );
}
