import { EventEmitter } from 'node:events';
import { createApp } from './app.js';
import { createAuth } from './auth.js';
import { loadConfig } from './config.js';
import { createIngest } from './ingest.js';
import { startMqtt } from './mqtt.js';
import { createMemoryStore } from './store/memory.js';
import { createMongoStore } from './store/mongo.js';

const config = loadConfig();
const store = config.store === 'memory'
  ? createMemoryStore({ retentionDays: config.retentionDays })
  : await createMongoStore({
    uri: config.mongoUri, dbName: config.mongoDb, username: config.mongoUser, password: config.mongoPassword,
    retentionDays: config.retentionDays,
  });
if (config.store === 'memory') console.warn('[store] STORE=memory: nothing is kept after a restart');
if (config.retentionDays) {
  console.info(`[store] Sort events and Fill level readings are deleted ${config.retentionDays} days after they arrive`);
}

const bus = new EventEmitter();
bus.setMaxListeners(0);
const ingest = createIngest({ store, bus });
const mqtt = startMqtt({
  url: config.mqttUrl, username: config.mqttUsername, password: config.mqttPassword,
  clientId: config.mqttClientId, ingest,
});
const auth = createAuth({ password: config.dashboardPassword, secret: config.sessionSecret });
if (!auth.enabled) console.warn('[api] DASHBOARD_PASSWORD is empty: anyone who can reach this port can read the data');
const app = createApp({
  store, bus, ingest, mqttStatus: mqtt.status, webRoot: config.webRoot, corsOrigin: config.corsOrigin, auth,
});
const server = app.listen(config.port, config.host, () => {
  console.info(`[api] http://${config.host}:${server.address().port} (store: ${store.kind})`);
});

let stopping = false;
async function stop(signal) {
  if (stopping) return;
  stopping = true;
  console.info(`[api] ${signal}: shutting down`);
  app.closeStreams();
  server.close();
  await mqtt.close().catch(() => {});
  await store.close().catch(() => {});
  process.exit(0);
}
process.on('SIGINT', () => stop('SIGINT'));
process.on('SIGTERM', () => stop('SIGTERM'));
