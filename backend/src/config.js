// Configuration from environment variables (see .env.example at the repo root).
import { fileURLToPath } from 'node:url';

function port(env, name, fallback) {
  const raw = env[name];
  if (raw === undefined || raw === '') return fallback;
  const value = Number(raw);
  if (!Number.isInteger(value) || value < 0 || value > 65535) throw new Error(`${name} must be a port number`);
  return value;
}

// Days that Sort events and Fill level readings are kept. 0 keeps everything.
function retentionDays(env) {
  const raw = env.RETENTION_DAYS;
  if (raw === undefined || raw === '') return 0;
  const value = /^\d{1,4}$/.test(raw) ? Number(raw) : NaN; // digits only: this setting deletes data
  // The dashboard's longest period is 30 days: keeping less would make it show less than it says.
  if (Number.isNaN(value) || (value > 0 && value < 30) || value > 3650) {
    throw new Error('RETENTION_DAYS must be 0 (keep everything) or a whole number of days from 30 to 3650');
  }
  return value;
}

export function loadConfig(env = process.env) {
  const store = env.STORE || 'mongo';
  if (!['mongo', 'memory'].includes(store)) throw new Error('STORE must be mongo or memory');
  if (Boolean(env.MONGODB_USER) !== Boolean(env.MONGODB_PASSWORD)) {
    throw new Error('Set both MONGODB_USER and MONGODB_PASSWORD, or neither');
  }
  return {
    port: port(env, 'BACKEND_PORT', 3000),
    host: env.BACKEND_HOST || '0.0.0.0',
    store,
    mongoUri: env.MONGODB_URI || 'mongodb://127.0.0.1:27017',
    mongoDb: env.MONGODB_DB || 'smartbin',
    mongoUser: env.MONGODB_USER || '',
    mongoPassword: env.MONGODB_PASSWORD || '',
    retentionDays: retentionDays(env),
    mqttUrl: env.MQTT_URL || 'mqtt://127.0.0.1:1883',
    mqttUsername: env.MQTT_USERNAME || '',
    mqttPassword: env.MQTT_PASSWORD || '',
    mqttClientId: env.MQTT_CLIENT_ID || 'smartbin-backend',
    // The built React app (`npm run build` in web/). Missing folder: the API runs without a page.
    webRoot: env.WEB_ROOT ?? fileURLToPath(new URL('../../web/dist', import.meta.url)),
    corsOrigin: env.CORS_ORIGIN || '',
    // Empty: the API is open. Set it and the dashboard asks for this password.
    dashboardPassword: env.DASHBOARD_PASSWORD || '',
    sessionSecret: env.SESSION_SECRET || '',
  };
}
