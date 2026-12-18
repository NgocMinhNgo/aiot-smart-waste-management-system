// MQTT subscriber for the three Station topics.
import mqtt from 'mqtt';
import { TOPIC_FILTERS } from './contract.js';

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

export function startMqtt({
  url, username, password, clientId = 'smartbin-backend', ingest, log = console,
  storeRetries = 5, storeRetryDelayMs = 1000,
}) {
  // clean: false keeps a session on the broker. If the backend is down while Stations
  // keep publishing, the broker queues their QoS 1 messages and hands them over on reconnect.
  const client = mqtt.connect(url, {
    clientId, clean: false, username: username || undefined, password: password || undefined,
    reconnectPeriod: 2000, connectTimeout: 10000, resubscribe: false,
  });
  let closing = false;

  client.on('connect', () => {
    log.info(`[mqtt] connected to ${url}`);
    client.subscribe(Object.fromEntries(TOPIC_FILTERS.map((filter) => [filter, { qos: 1 }])), (error) => {
      if (error) log.error('[mqtt] subscribe failed:', error.message);
    });
  });
  client.on('reconnect', () => log.info('[mqtt] reconnecting'));
  client.on('error', (error) => log.error('[mqtt]', error.message));

  // mqtt.js sends the PUBACK only after this callback succeeds, and handles one message
  // at a time. A message is acknowledged once it is stored, or once it is known to be invalid.
  client.handleMessage = (packet, done) => {
    (async () => {
      for (let attempt = 1; ; attempt += 1) {
        try {
          await ingest.handle(packet.topic, packet.payload);
          return done();
        } catch (error) {
          log.error(`[mqtt] store failed for ${packet.topic} (attempt ${attempt}):`, error.message);
          if (closing || attempt >= storeRetries) {
            // Not acknowledged: drop the connection so the broker delivers it again.
            if (!closing) setTimeout(() => client.reconnect(), storeRetryDelayMs).unref();
            return done(error);
          }
          await sleep(storeRetryDelayMs);
        }
      }
    })();
  };

  return {
    client,
    status: () => ({ connected: client.connected, url: url.replace(/\/\/[^@/]*@/, '//') }),
    close: () => {
      closing = true;
      return client.endAsync(true);
    },
  };
}
