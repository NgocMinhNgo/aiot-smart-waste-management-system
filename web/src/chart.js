// Pure helpers for the Fill level history chart (FillChart.jsx).
//
// A Station reports a level only when it changes enough, so between two reports the
// honest picture is "still about the last value": a step, not a slope.

// API rows -> [{ t, organic, recyclable, non_recyclable }], oldest first.
export function toPoints(history) {
  return history
    .map((row) => ({ t: Date.parse(row.ts), organic: row.organic, recyclable: row.recyclable, non_recyclable: row.non_recyclable }))
    .filter((point) => Number.isFinite(point.t))
    .sort((a, b) => a.t - b.t);
}

// Runs of one Compartment between `start` and `end`: [[{ from, to, value }, ...], ...].
// A reading of null (no sensor value) ends a run; the next valid one starts a new run.
export function stepRuns(points, key, start, end) {
  const runs = [];
  let run = null;
  points.forEach((point, index) => {
    const value = point[key];
    const from = Math.max(point.t, start);
    const to = Math.min(index + 1 < points.length ? points[index + 1].t : end, end);
    if (value === null || value === undefined || to <= start || from >= end) {
      if (value === null || value === undefined) run = null;
      return;
    }
    if (!run) {
      run = [];
      runs.push(run);
    }
    run.push({ from, to, value });
  });
  return runs;
}

// The level a Compartment had at time `t`: its last report at or before `t`.
export function valueAt(points, key, t) {
  let value = null;
  for (const point of points) {
    if (point.t > t) break;
    value = point[key] ?? null;
  }
  return value;
}

// The crosshair snaps to moments something was reported, plus the two edges of the window.
export function snapTimes(points, start, end) {
  const inside = points.map((point) => point.t).filter((t) => t > start && t < end);
  return [start, ...inside, end];
}

export function nearest(times, t) {
  return times.reduce((best, candidate) => (Math.abs(candidate - t) < Math.abs(best - t) ? candidate : best), times[0]);
}

const two = (value) => String(value).padStart(2, '0');

// Axis and tooltip time: clock for a day's window, date for longer ones.
export function formatAxisTime(t, spanMs) {
  const time = new Date(t);
  const clock = `${two(time.getHours())}:${two(time.getMinutes())}`;
  const date = `${two(time.getDate())}/${two(time.getMonth() + 1)}`;
  return spanMs <= 36 * 3600e3 ? clock : date;
}

export function formatMoment(t) {
  const time = new Date(t);
  return `${two(time.getDate())}/${two(time.getMonth() + 1)} ${two(time.getHours())}:${two(time.getMinutes())}`;
}
