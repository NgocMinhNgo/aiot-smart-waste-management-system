# infra/certs

Certificates for MQTT over TLS, made by `tools/certs/make-certs.sh`. Everything in this
folder except this file is git-ignored: **never commit a `.key`**.

| File | Who uses it |
|---|---|
| `ca.crt` | Broker and every Station: the internal CA they both trust |
| `ca.key` | Only `make-certs.sh`, to sign. Whoever holds it can mint a Station |
| `server.crt`, `server.key` | Mosquitto (mounted read-only by `docker-compose.yml`) |
| `<STATION_ID>.crt`, `.key` | That Station's firmware, compiled in when `.env` has `MQTT_TLS=1` |

When this folder holds `ca.crt`, `server.crt` and `server.key`, the broker opens port 8883
and requires a client certificate. See `docs/security/security-review.md` for the full setup.
