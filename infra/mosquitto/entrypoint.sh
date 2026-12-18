#!/bin/sh
# Start Mosquitto with or without a password, depending on MQTT_USERNAME / MQTT_PASSWORD.
# The password never touches the repository: it is hashed into a file inside the container.
set -eu

CONF=/tmp/mosquitto.conf
PASSWD=/tmp/mosquitto.passwd
cp /smartbin/mosquitto.conf "$CONF"

if [ -n "${MQTT_USERNAME:-}" ]; then
  if [ -z "${MQTT_PASSWORD:-}" ]; then
    echo "MQTT_USERNAME is set but MQTT_PASSWORD is empty" >&2
    exit 1
  fi
  : > "$PASSWD"
  chmod 0700 "$PASSWD"
  mosquitto_passwd -b "$PASSWD" "$MQTT_USERNAME" "$MQTT_PASSWORD"
  chown mosquitto:mosquitto "$PASSWD"
  printf '\nallow_anonymous false\npassword_file %s\n' "$PASSWD" >> "$CONF"
  echo "Mosquitto: password required for user '$MQTT_USERNAME'"
else
  printf '\nallow_anonymous true\n' >> "$CONF"
  echo "Mosquitto: WARNING, anyone on the network can publish. Set MQTT_USERNAME and MQTT_PASSWORD in .env." >&2
fi

exec /docker-entrypoint.sh /usr/sbin/mosquitto -c "$CONF"
