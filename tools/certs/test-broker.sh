#!/usr/bin/env bash
# Proves what the broker accepts and, above all, what it refuses (docs/security/security-review.md,
# section 3). Starts a throwaway Mosquitto with the repo's real entrypoint and throwaway
# certificates (plus a rogue CA), runs broker-scenarios.sh inside it, then removes everything.
# Touches neither infra/certs nor the running SmartBin stack. Needs Docker and openssl.
#
#   tools/certs/test-broker.sh
set -euo pipefail
export MSYS_NO_PATHCONV=1

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
TMP="$(mktemp -d)"
NAME="smartbin-broker-test-$$"
trap 'docker rm -f "$NAME" >/dev/null 2>&1 || true; rm -rf "$TMP"' EXIT

host_path() { if command -v cygpath >/dev/null; then cygpath -w "$1"; else echo "$1"; fi; }

SMARTBIN_CERTS_DIR="$TMP" "$HERE/make-certs.sh" 127.0.0.1 sb-01 sb-02 >/dev/null
(
  cd "$TMP"
  openssl req -x509 -newkey rsa:2048 -nodes -keyout rogue-ca.key -out rogue-ca.crt -days 1 -subj "/CN=Rogue CA" 2>/dev/null
  openssl req -newkey rsa:2048 -nodes -keyout rogue.key -out rogue.csr -subj "/CN=sb-01" 2>/dev/null
  openssl x509 -req -in rogue.csr -CA rogue-ca.crt -CAkey rogue-ca.key -CAcreateserial -out rogue.crt -days 1 2>/dev/null
  chmod 644 ./*  # readable inside the container; these keys die with this run
)

docker run -d --name "$NAME" -e MQTT_USERNAME=backend -e MQTT_PASSWORD=bench-pw \
  -v "$(host_path "$ROOT/infra/mosquitto"):/smartbin:ro" -v "$(host_path "$TMP"):/smartbin-certs:ro" \
  --entrypoint /bin/sh eclipse-mosquitto:2.0 /smartbin/entrypoint.sh >/dev/null
sleep 3
docker cp "$(host_path "$HERE/broker-scenarios.sh")" "$NAME:/tmp/broker-scenarios.sh"
status=0
docker exec "$NAME" sh /tmp/broker-scenarios.sh || status=$?
echo "--- broker log, refusals:"
docker logs "$NAME" 2>&1 | grep -E "OpenSSL Error|not authorised" || true
exit $status
