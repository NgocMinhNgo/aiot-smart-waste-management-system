#!/usr/bin/env node
// A Station without hardware: publishes what the DevKit firmware would publish
// (docs/contracts/mqtt.md), so the backend and the dashboard can be tried on their own.
//
//   node scripts/simulate-station.js --station sb-01 --interval 2 --count 30
//
import mqtt from 'mqtt';
import { parseArgs } from 'node:util';

const LABELS = ['organic', 'recyclable', 'non_recyclable'];
const FULL = 90;

const { values: args } = parseArgs({
  options: {
    url: { type: 'string', default: process.env.MQTT_URL || 'mqtt://127.0.0.1:1883' },
    username: { type: 'string', default: process.env.MQTT_USERNAME || '' },
    password: { type: 'string', default: process.env.MQTT_PASSWORD || '' },
    station: { type: 'string', default: 'sb-01' },
    interval: { type: 'string', default: '2' },
    count: { type: 'string', default: '0' },
    boot: { type: 'string', default: String(Math.floor(Date.now() / 1000) % 60000) },
    'start-fill': { type: 'string', default: '10,40,82' },
    'no-label-rate': { type: 'string', default: '0.08' },
    'duplicate-rate': { type: 'string', default: '0.15' },
    'no-clock': { type: 'boolean', default: false },
    help: { type: 'boolean', short: 'h', default: false },
  },
});

if (args.help) {
  console.log(`Simulate one SmartBin Station over MQTT.
  --url <mqtt url>         broker (default mqtt://127.0.0.1:1883, or MQTT_URL)
  --station <id>           Station ID (default sb-01)
  --interval <seconds>     time between Sort events (default 2)
  --count <n>              stop after n Sort events; 0 runs until Ctrl+C
  --boot <n>               boot counter used in eventId "<boot>-<seq>"
  --start-fill a,b,c       starting Fill level of organic,recyclable,non_recyclable
  --no-label-rate <0..1>   share of Sort events the camera board does not answer
  --duplicate-rate <0..1>  share of events published twice, as QoS 1 may do
  --no-clock               omit ts, like a Station whose clock was never synced`);
  process.exit(0);
}

const interval = Number(args.interval) * 1000;
const count = Number(args.count);
const fill = Object.fromEntries(LABELS.map((label, i) => [label, Number(args['start-fill'].split(',')[i])]));
if (!(interval > 0) || !(count >= 0) || LABELS.some((label) => !(fill[label] >= 0 && fill[label] <= 100))) {
  console.error('Invalid --interval, --count or --start-fill');
  process.exit(2);
}

const topic = (kind) => `smartbin/${args.station}/${kind}`;
const ts = () => (args['no-clock'] ? {} : { ts: Math.floor(Date.now() / 1000) });
const client = mqtt.connect(args.url, {
  clientId: `smartbin-${args.station}`, clean: true,
  username: args.username || undefined, password: args.password || undefined,
  will: { topic: topic('online'), payload: 'false', qos: 1, retain: true },
});

let sequence = 0;
let lastSent = null;
let timer = null;

// The Station works with whole percent, for the Full check and for what it reports.
const level = (label) => Math.round(fill[label]);

// Same rule as the firmware (sb::FillReporter): 5 points from the last value sent,
// or a Compartment that became or stopped being Full.
function publishFill(force) {
  const levels = Object.fromEntries(LABELS.map((label) => [label, level(label)]));
  const changed = !lastSent || LABELS.some((label) =>
    Math.abs(levels[label] - lastSent[label]) >= 5 || (levels[label] >= FULL) !== (lastSent[label] >= FULL));
  if (!force && !changed) return;
  lastSent = levels;
  client.publish(topic('fill'), JSON.stringify({ ...levels, ...ts() }), { qos: 1, retain: true });
  console.log('fill  ', JSON.stringify(levels));
}

function sortOnce() {
  sequence += 1;
  const eventId = `${args.boot}-${sequence}`;
  let event;
  if (Math.random() < Number(args['no-label-rate'])) {
    event = { eventId, outcome: 'rejected', reason: 'no_label', ...ts() };
  } else {
    const label = LABELS[Math.floor(Math.random() * LABELS.length)];
    const confidence = Math.round((0.6 + Math.random() * 0.39) * 1000) / 1000;
    if (level(label) >= FULL) {
      event = { eventId, label, confidence, outcome: 'rejected', reason: 'full', ...ts() };
    } else {
      event = { eventId, label, confidence, outcome: 'sorted', ...ts() };
      fill[label] = Math.min(100, fill[label] + 1 + Math.random() * 3);
    }
  }
  const payload = JSON.stringify(event);
  client.publish(topic('event'), payload, { qos: 1 });
  if (Math.random() < Number(args['duplicate-rate'])) client.publish(topic('event'), payload, { qos: 1 });
  console.log('event ', payload);
  publishFill(false);
  if (count && sequence >= count) stop();
}

function stop() {
  clearInterval(timer);
  // A clean stop still reports offline; an unplugged Station relies on the Last Will.
  client.publish(topic('online'), 'false', { qos: 1, retain: true }, () => client.end());
}

client.on('connect', () => {
  console.log(`Station ${args.station} connected to ${args.url}`);
  client.publish(topic('online'), 'true', { qos: 1, retain: true });
  publishFill(true);
  if (!timer) timer = setInterval(sortOnce, interval);
});
client.on('error', (error) => console.error('mqtt:', error.message));
process.on('SIGINT', stop);
