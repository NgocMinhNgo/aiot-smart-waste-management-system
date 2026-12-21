#!/bin/sh
# Start Mosquitto with or without a password, depending on MQTT_USERNAME / MQTT_PASSWORD,
# and with an MQTT over TLS port (8883, mutual authentication) when infra/certs holds a
# server certificate (tools/certs/make-certs.sh). docs/security/security-review.md explains why.
# The password never touches the repository: it is hashed into a file inside the container.
set -eu

CONF=/tmp/mosquitto.conf
PASSWD=/tmp/mosquitto.passwd
ACL=/tmp/mosquitto.acl
CERTS_IN=/smartbin-certs
CERTS=/tmp/certs
cp /smartbin/mosquitto.conf "$CONF"

tls=false
if [ -f "$CERTS_IN/ca.crt" ] && [ -f "$CERTS_IN/server.crt" ] && [ -f "$CERTS_IN/server.key" ]; then
  tls=true
fi

if [ -n "${MQTT_USERNAME:-}" ]; then
  if [ -z "${MQTT_PASSWORD:-}" ]; then
    echo "MQTT_USERNAME is set but MQTT_PASSWORD is empty" >&2
    exit 1
  fi
  : > "$PASSWD"
  chmod 0700 "$PASSWD"
  mosquitto_passwd -b "$PASSWD" "$MQTT_USERNAME" "$MQTT_PASSWORD"
  chown mosquitto:mosquitto "$PASSWD"

  # Least privilege per client. Anything not granted here is refused.
  {
    echo "# The password account: backend, broker healthcheck and the serial bridge."
    echo "user $MQTT_USERNAME"
    echo "topic readwrite smartbin/#"
    echo
    echo "# Stations on the TLS port: their username is their certificate's CN, which is their"
    echo "# STATION_ID. Each may write only its own three topics and read nothing, so a board that"
    echo "# is stolen or cloned cannot speak for another Station or listen to the others."
    echo "pattern write smartbin/%u/event"
    echo "pattern write smartbin/%u/fill"
    echo "pattern write smartbin/%u/online"
  } > "$ACL"
  chmod 0700 "$ACL"
  chown mosquitto:mosquitto "$ACL"

  printf '\nallow_anonymous false\npassword_file %s\nacl_file %s\n' "$PASSWD" "$ACL" >> "$CONF"
  echo "Mosquitto: password required for user '$MQTT_USERNAME', topic ACL on"
else
  if [ "$tls" = true ]; then
    echo "infra/certs holds TLS certificates, so set MQTT_USERNAME and MQTT_PASSWORD too:" >&2
    echo "the TLS port gives each Station rights by topic, which needs the ACL that comes with a password." >&2
    exit 1
  fi
  printf '\nallow_anonymous true\n' >> "$CONF"
  echo "Mosquitto: WARNING, anyone on the network can publish. Set MQTT_USERNAME and MQTT_PASSWORD in .env." >&2
fi

if [ "$tls" = true ]; then
  # Copied so the private key can be owned by mosquitto and unreadable by anyone else.
  mkdir -p "$CERTS"
  cp "$CERTS_IN/ca.crt" "$CERTS_IN/server.crt" "$CERTS_IN/server.key" "$CERTS/"
  chown -R mosquitto:mosquitto "$CERTS"
  chmod 0600 "$CERTS/server.key"
  cat >> "$CONF" <<EOF

# MQTT over TLS for Stations. A client must show a certificate signed by our internal CA
# (mutual authentication); the certificate's CN becomes its username for the ACL.
listener 8883 0.0.0.0
cafile $CERTS/ca.crt
certfile $CERTS/server.crt
keyfile $CERTS/server.key
tls_version tlsv1.2
require_certificate true
use_identity_as_username true
EOF
  echo "Mosquitto: TLS port 8883 on, client certificate required"
fi

exec /docker-entrypoint.sh /usr/sbin/mosquitto -c "$CONF"
