#!/bin/sh
# Healthy when a client can connect and subscribe (-E exits once the broker confirms).
set -eu
if [ -n "${MQTT_USERNAME:-}" ]; then
  exec mosquitto_sub -h 127.0.0.1 -u "$MQTT_USERNAME" -P "$MQTT_PASSWORD" -t smartbin/healthcheck -E -W 3
fi
exec mosquitto_sub -h 127.0.0.1 -t smartbin/healthcheck -E -W 3
