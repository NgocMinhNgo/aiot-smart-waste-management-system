import assert from 'node:assert/strict';
import { describe, test } from 'node:test';
import { loadConfig } from '../src/config.js';

describe('configuration', () => {
  test('defaults need no environment at all', () => {
    const config = loadConfig({});
    assert.equal(config.port, 3000);
    assert.equal(config.store, 'mongo');
    assert.equal(config.mongoUri, 'mongodb://127.0.0.1:27017');
    assert.equal(config.mqttUrl, 'mqtt://127.0.0.1:1883');
    assert.equal(config.dashboardPassword, '');
    assert.equal(config.retentionDays, 0, 'nothing is deleted unless asked');
  });

  test('RETENTION_DAYS: empty or 0 keeps everything, otherwise 30 days or more', () => {
    assert.equal(loadConfig({ RETENTION_DAYS: '' }).retentionDays, 0);
    assert.equal(loadConfig({ RETENTION_DAYS: '0' }).retentionDays, 0);
    assert.equal(loadConfig({ RETENTION_DAYS: '30' }).retentionDays, 30);
    assert.equal(loadConfig({ RETENTION_DAYS: '365' }).retentionDays, 365);
    // Less than the dashboard's longest period, or not a whole number of days: refuse to start
    // rather than delete on a guess.
    for (const value of ['1', '29', '-30', '30.5', '90d', 'forever', '3651', ' ', '3e1', '0x1e', ' 30']) {
      assert.throws(() => loadConfig({ RETENTION_DAYS: value }), /RETENTION_DAYS/, value);
    }
  });

  test('the database login is both values or neither', () => {
    assert.equal(loadConfig({ MONGODB_USER: 'u', MONGODB_PASSWORD: 'p' }).mongoUser, 'u');
    assert.throws(() => loadConfig({ MONGODB_USER: 'u' }), /MONGODB_USER/);
    assert.throws(() => loadConfig({ MONGODB_PASSWORD: 'p' }), /MONGODB_USER/);
  });

  test('a wrong port or store name stops the start', () => {
    assert.throws(() => loadConfig({ BACKEND_PORT: '70000' }), /BACKEND_PORT/);
    assert.throws(() => loadConfig({ BACKEND_PORT: 'web' }), /BACKEND_PORT/);
    assert.throws(() => loadConfig({ STORE: 'sqlite' }), /STORE/);
  });
});
