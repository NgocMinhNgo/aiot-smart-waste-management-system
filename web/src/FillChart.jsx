// Fill level over time: one stepped line per Compartment, the Full threshold as a dashed
// reference, a crosshair that reads all three at once, and a table with the same numbers.
import { useEffect, useMemo, useRef, useState } from 'react';
import { formatAxisTime, formatMoment, nearest, snapTimes, stepRuns, toPoints, valueAt } from './chart.js';
import { LABELS } from './lib.js';

const HEIGHT = 210;
const MARGIN = { top: 14, right: 46, bottom: 24, left: 30 };
const LABEL_GAP = 14; // end labels closer than this would overlap: leave them to the legend

function useWidth(fallback) {
  const frame = useRef(null);
  const [width, setWidth] = useState(fallback);
  useEffect(() => {
    if (!frame.current || typeof ResizeObserver === 'undefined') return undefined;
    const observer = new ResizeObserver(([entry]) => setWidth(Math.max(240, Math.round(entry.contentRect.width))));
    observer.observe(frame.current);
    return () => observer.disconnect();
  }, []);
  return [frame, width];
}

export function FillChart({ history, days, fullAt, now = Date.now() }) {
  const [frame, width] = useWidth(660);
  const [picked, setPicked] = useState(null); // time under the crosshair
  const [asTable, setAsTable] = useState(false);

  const end = now;
  const start = end - days * 24 * 3600e3;
  const points = useMemo(() => toPoints(history), [history]);
  const times = useMemo(() => snapTimes(points, start, end), [points, start, end]);

  const plotWidth = width - MARGIN.left - MARGIN.right;
  const plotHeight = HEIGHT - MARGIN.top - MARGIN.bottom;
  const x = (t) => MARGIN.left + ((t - start) / (end - start)) * plotWidth;
  const y = (value) => MARGIN.top + (1 - value / 100) * plotHeight;

  const series = LABELS.map(({ key, name }) => {
    const runs = stepRuns(points, key, start, end);
    const path = runs
      .map((run) => run.map((step, index) => `${index ? 'V' : 'M'}${index ? '' : `${x(step.from).toFixed(1)} `}${y(step.value).toFixed(1)} H${x(step.to).toFixed(1)}`).join(' '))
      .join(' ');
    return { key, name, path, last: valueAt(points, key, end) };
  });
  const empty = series.every((item) => item.path === '');

  // A value at each line's end, unless two ends sit too close to label both.
  const ends = series.filter((item) => item.last !== null).sort((a, b) => b.last - a.last);
  const labelEnds = ends.every((item, index) => index === 0 || y(item.last) - y(ends[index - 1].last) >= LABEL_GAP);

  function pick(event) {
    const box = event.currentTarget.getBoundingClientRect();
    if (!box.width) return;
    const t = start + ((event.clientX - box.left - MARGIN.left) / plotWidth) * (end - start);
    setPicked(nearest(times, Math.min(Math.max(t, start), end)));
  }

  function step(event) {
    if (event.key !== 'ArrowLeft' && event.key !== 'ArrowRight') return;
    event.preventDefault();
    const index = picked === null ? times.length - 1 : times.indexOf(picked);
    const next = Math.min(Math.max(index + (event.key === 'ArrowLeft' ? -1 : 1), 0), times.length - 1);
    setPicked(times[next]);
  }

  const ticks = [0, 1 / 3, 2 / 3, 1].map((share) => start + share * (end - start));
  const tooltipLeft = picked === null ? 0 : Math.min(Math.max(x(picked), 80), width - 80);

  return (
    <section className="card chart">
      <div className="bar">
        <h2>Mức đầy</h2>
        <button type="button" className="ghost" aria-pressed={asTable} onClick={() => setAsTable(!asTable)}>
          Bảng
        </button>
      </div>
      <ul className="legend">
        {LABELS.map(({ key, name }) => (
          <li key={key} data-kind={key}>
            <i aria-hidden="true" />
            {name}
          </li>
        ))}
      </ul>

      {empty && <p className="muted">Chưa có dữ liệu.</p>}

      {!empty && !asTable && (
        <div className="plot" ref={frame}>
          <svg
            width={width}
            height={HEIGHT}
            viewBox={`0 0 ${width} ${HEIGHT}`}
            role="img"
            aria-label="Mức đầy theo thời gian. Dùng phím mũi tên trái, phải để đọc từng thời điểm."
            tabIndex={0}
            onPointerMove={pick}
            onPointerDown={pick}
            onPointerLeave={() => setPicked(null)}
            onKeyDown={step}
            onBlur={() => setPicked(null)}
          >
            {[0, 50, 100].map((value) => (
              <g key={value}>
                <line className="grid" x1={MARGIN.left} x2={width - MARGIN.right} y1={y(value)} y2={y(value)} />
                <text className="tick" x={MARGIN.left - 6} y={y(value) + 4} textAnchor="end">
                  {value}
                </text>
              </g>
            ))}
            {ticks.map((t, index) => (
              <text
                key={t}
                className="tick"
                x={x(t)}
                y={HEIGHT - 6}
                textAnchor={index === 0 ? 'start' : index === ticks.length - 1 ? 'end' : 'middle'}
              >
                {formatAxisTime(t, end - start)}
              </text>
            ))}

            <line className="limit" x1={MARGIN.left} x2={width - MARGIN.right} y1={y(fullAt)} y2={y(fullAt)} />
            <text className="tick" x={MARGIN.left + 4} y={y(fullAt) - 5}>
              Đầy {fullAt}
            </text>

            {series.map((item) => (
              <path key={item.key} className="line" data-kind={item.key} d={item.path} />
            ))}
            {ends.map((item) => (
              <g key={item.key} data-kind={item.key}>
                <circle className="end" cx={x(end)} cy={y(item.last)} r="4.5" />
                {labelEnds && (
                  <text className="value" x={x(end) + 9} y={y(item.last) + 4}>
                    {item.last}%
                  </text>
                )}
              </g>
            ))}

            {picked !== null && (
              <g>
                <line className="cross" x1={x(picked)} x2={x(picked)} y1={MARGIN.top} y2={HEIGHT - MARGIN.bottom} />
                {series.map((item) => {
                  const value = valueAt(points, item.key, picked);
                  return value === null ? null : (
                    <circle key={item.key} className="end" data-kind={item.key} cx={x(picked)} cy={y(value)} r="4.5" />
                  );
                })}
              </g>
            )}
          </svg>

          {picked !== null && (
            <div className="tip" style={{ left: `${tooltipLeft}px` }} role="status">
              <div className="tip-time">{formatMoment(picked)}</div>
              {series.map((item) => {
                const value = valueAt(points, item.key, picked);
                return (
                  <div className="tip-row" key={item.key} data-kind={item.key}>
                    <i aria-hidden="true" />
                    <b>{value === null ? '—' : `${value}%`}</b>
                    <span>{item.name}</span>
                  </div>
                );
              })}
            </div>
          )}
        </div>
      )}

      {!empty && asTable && (
        <div className="table-scroll">
          <table className="plain">
            <thead>
              <tr>
                <th>Lúc</th>
                {LABELS.map(({ key, name }) => (
                  <th key={key}>{name}</th>
                ))}
              </tr>
            </thead>
            <tbody>
              {[...points].reverse().map((point) => (
                <tr key={point.t}>
                  <td>{formatMoment(point.t)}</td>
                  {LABELS.map(({ key }) => (
                    <td key={key}>{point[key] === null || point[key] === undefined ? '—' : `${point[key]}%`}</td>
                  ))}
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      )}
    </section>
  );
}
