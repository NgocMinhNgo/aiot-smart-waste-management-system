import { expect, test } from 'vitest';
import { nearest, snapTimes, stepRuns, toPoints, valueAt } from './chart.js';

const H = 3600e3;
const at = (hour) => new Date(Date.UTC(2026, 11, 14, hour)).toISOString();
const history = [
  { organic: 10, recyclable: 50, non_recyclable: null, ts: at(0) }, // before the window: carried in
  { organic: 20, recyclable: 50, non_recyclable: 70, ts: at(4) },
  { organic: 20, recyclable: null, non_recyclable: 75, ts: at(6) },
  { organic: 35, recyclable: 60, non_recyclable: 92, ts: at(9) },
];
const points = toPoints(history);
const start = Date.parse(at(2));
const end = Date.parse(at(12));
const hours = (runs) => runs.map((run) => run.map((step) => [(step.from - start) / H, (step.to - start) / H, step.value]));

test('a level holds until the next report, and the window clips it', () => {
  // Carried in at 10 from the left edge (hour 2), then 20 from hour 4, 35 from hour 9 to the end.
  expect(hours(stepRuns(points, 'organic', start, end))).toEqual([[[0, 2, 10], [2, 4, 20], [4, 7, 20], [7, 10, 35]]]);
});

test('a reading without a value breaks the line', () => {
  expect(hours(stepRuns(points, 'recyclable', start, end))).toEqual([[[0, 2, 50], [2, 4, 50]], [[7, 10, 60]]]);
  expect(hours(stepRuns(points, 'non_recyclable', start, end))).toEqual([[[2, 4, 70], [4, 7, 75], [7, 10, 92]]]);
  expect(stepRuns([], 'organic', start, end)).toEqual([]);
});

test('the level at a moment is the last report at or before it', () => {
  expect(valueAt(points, 'organic', Date.parse(at(5)))).toBe(20);
  expect(valueAt(points, 'organic', Date.parse(at(9)))).toBe(35);
  expect(valueAt(points, 'recyclable', Date.parse(at(7)))).toBe(null);
  expect(valueAt(points, 'non_recyclable', Date.parse(at(1)))).toBe(null);
  expect(valueAt([], 'organic', end)).toBe(null);
});

test('the crosshair snaps to reports inside the window and to its two edges', () => {
  const times = snapTimes(points, start, end);
  expect(times.map((t) => (t - start) / H)).toEqual([0, 2, 4, 7, 10]);
  expect((nearest(times, start + 2.9 * H) - start) / H).toBe(2);
  expect((nearest(times, start + 3.1 * H) - start) / H).toBe(4);
  expect(nearest(times, end + 5 * H)).toBe(end);
});

test('rows come out oldest first whatever order they arrive in', () => {
  expect(toPoints([...history].reverse()).map((point) => point.organic)).toEqual([10, 20, 20, 35]);
  expect(toPoints([{ ts: 'not a date', organic: 1, recyclable: 1, non_recyclable: 1 }])).toEqual([]);
});
