import { LABEL_NAME, REASON_NAME, formatPercent, formatTime } from './lib.js';
import { Tabs } from './Tabs.jsx';

const FILTERS = [
  ['', 'Tất cả'],
  ['sorted', 'Phân loại'],
  ['rejected', 'Từ chối'],
];

// A sorted row needs no remark; only a rejected one says why.
// `canMore`: the list came back full, so older Sort events may exist. `capped`: no more can be asked for.
export function Events({ events, outcome, onOutcome, canMore = false, busy = false, capped = false, onMore }) {
  return (
    <section className="card">
      <div className="bar">
        <h2>Gần đây</h2>
        <Tabs label="Kết quả" options={FILTERS} value={outcome} onChange={onOutcome} />
      </div>
      {events.length === 0 ? (
        <p className="muted">Chưa có lượt nào.</p>
      ) : (
        <table className="rows">
          <thead className="hidden">
            <tr>
              <th>Giờ</th>
              <th>Nhãn</th>
              <th>Tin cậy</th>
              <th>Từ chối</th>
            </tr>
          </thead>
          <tbody>
            {events.map((event) => (
              <tr key={event.eventId} title={event.eventId}>
                <td className="time">
                  {formatTime(event.ts)}
                  {event.tsSource === 'backend' && <span title="Giờ máy chủ nhận, đồng hồ trạm chưa đồng bộ"> ~</span>}
                </td>
                <td className="what">
                  <i className="dot" data-kind={event.label ?? undefined} aria-hidden="true" />
                  {event.label ? (LABEL_NAME[event.label] ?? event.label) : '—'}
                </td>
                <td className="num">{formatPercent(event.confidence)}</td>
                <td className="why">
                  {event.outcome === 'rejected' && (
                    <span className="tag">
                      <i aria-hidden="true" />
                      {REASON_NAME[event.reason] ?? event.reason}
                    </span>
                  )}
                </td>
              </tr>
            ))}
          </tbody>
        </table>
      )}
      {canMore && (
        <button type="button" className="ghost more" disabled={busy} onClick={onMore}>
          Xem thêm
        </button>
      )}
      {capped && <p className="muted">{events.length} lượt gần nhất</p>}
    </section>
  );
}
