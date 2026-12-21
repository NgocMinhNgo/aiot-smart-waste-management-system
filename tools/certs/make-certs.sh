#!/usr/bin/env bash
# Internal certificate authority for MQTT over TLS with mutual authentication.
#
#   tools/certs/make-certs.sh                    broker address and Station from .env
#   tools/certs/make-certs.sh 192.168.1.10 sb-01 sb-02
#
# Writes into infra/certs/ (git-ignored, never commit it):
#   ca.key, ca.crt            the internal CA. ca.key signs everything: keep it off any shared drive.
#   server.key, server.crt    the broker. Its SAN lists the address the Stations connect to.
#   <station>.key/.crt        one key pair per Station, CN = STATION_ID (the broker's ACL uses it).
# An existing CA, server or Station certificate is kept; delete the files to issue new ones.
# Works in Git Bash on Windows (needs openssl, which Git for Windows ships).
set -euo pipefail
export MSYS_NO_PATHCONV=1  # keep "/C=VN/..." subjects from being turned into Windows paths

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${SMARTBIN_CERTS_DIR:-$ROOT/infra/certs}"  # test-broker.sh points this at a throwaway folder
mkdir -p "$OUT"

env_value() {  # env_value KEY: the value from .env, quotes removed, empty when missing
  [ -f "$ROOT/.env" ] || return 0
  sed -n "s/^$1=//p" "$ROOT/.env" | tail -n 1 | tr -d '\r' | sed -e "s/^['\"]//" -e "s/['\"]\$//"
}

HOST="${1:-$(env_value MQTT_HOST)}"
[ -n "$HOST" ] || { echo "usage: $0 <broker IP or hostname> [station-id ...] (or set MQTT_HOST in .env)" >&2; exit 1; }
shift || true
STATIONS=("$@")
if [ ${#STATIONS[@]} -eq 0 ]; then
  STATIONS=("$(env_value STATION_ID)")
  [ -n "${STATIONS[0]}" ] || STATIONS=("sb-01")
fi

cd "$OUT"
SUBJ="/C=VN/O=HUST-IT4735-Group01"

if [ ! -f ca.key ]; then
  openssl genrsa -out ca.key 4096 2>/dev/null
  openssl req -new -x509 -days 3650 -sha256 -key ca.key -out ca.crt -subj "$SUBJ/CN=SmartBin Internal CA"
  echo "made the internal CA (10 years)"
fi

if [[ "$HOST" =~ ^[0-9.]+$ ]]; then SAN="IP:$HOST"; else SAN="DNS:$HOST"; fi
SAN="$SAN,DNS:localhost,IP:127.0.0.1"  # also lets tests on this machine verify the name

if [ ! -f server.crt ]; then
  openssl genrsa -out server.key 2048 2>/dev/null
  openssl req -new -key server.key -out server.csr -subj "$SUBJ/CN=$HOST"
  # The name a client checks must be in the SAN: libraries ignore the CN.
  printf 'subjectAltName=%s\nextendedKeyUsage=serverAuth\n' "$SAN" > server.ext
  openssl x509 -req -in server.csr -CA ca.crt -CAkey ca.key -CAcreateserial \
    -out server.crt -days 825 -sha256 -extfile server.ext 2>/dev/null
  rm -f server.csr server.ext
  echo "made the broker certificate for $SAN (825 days)"
else
  echo "kept server.crt: $(openssl x509 -in server.crt -noout -ext subjectAltName | tail -n 1 | xargs)"
fi

for STATION in "${STATIONS[@]}"; do
  [[ "$STATION" =~ ^[A-Za-z0-9][A-Za-z0-9_-]{0,31}$ ]] || { echo "not a STATION_ID: $STATION" >&2; exit 1; }
  if [ -f "$STATION.crt" ]; then echo "kept $STATION.crt"; continue; fi
  # Its own key pair: one dissected board must not expose the others, and it can be revoked alone.
  openssl genrsa -out "$STATION.key" 2048 2>/dev/null
  openssl req -new -key "$STATION.key" -out "$STATION.csr" -subj "$SUBJ/CN=$STATION"
  printf 'extendedKeyUsage=clientAuth\n' > device.ext
  openssl x509 -req -in "$STATION.csr" -CA ca.crt -CAkey ca.key -CAcreateserial \
    -out "$STATION.crt" -days 825 -sha256 -extfile device.ext 2>/dev/null
  rm -f "$STATION.csr" device.ext
  echo "made the certificate of Station $STATION (825 days)"
done

openssl verify -CAfile ca.crt server.crt "${STATIONS[@]/%/.crt}"
chmod 600 ./*.key 2>/dev/null || true
echo "done: $OUT"
