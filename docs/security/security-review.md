# SmartBin security review

Group 01, IT4735E. Method: course Chapter 4. The threat model follows the OWASP reference IoT
infrastructure (4.2), the review follows the OWASP IoT Top 10 – 2018 (4.3), and the handover
checklist is the course's twelve items (4.5.5). Only our own system was tested.

Status words: **Done** (in the repo, with evidence), **Opt-in** (built and tested, switched on
by configuration), **Not done** (residual risk, with the reason), **N/A** (with the reason).

## 1. The system as the OWASP reference model sees it

| OWASP component | In SmartBin | Links that can be attacked |
|---|---|---|
| IoT device | Station: ESP32 DevKit (sensors, servo, LCD, LED) + ESP32-S3 camera board, joined by UART | Wi-Fi to the broker; USB; the boards themselves |
| Control server | Mosquitto broker, Node/Express backend, MongoDB, all in Docker Compose on one laptop | MQTT 1883/8883 on the LAN; web port 8080 |
| Remote control app | React dashboard behind nginx | Browser to nginx `/api` |
| Configuration app | `.env` compiled into the firmware, flashed over USB (`pio run -t upload`) | The laptop and the USB cable |

A design decision that removes a whole class of attacks: **the Station subscribes to nothing**.
It only publishes `smartbin/<id>/event|fill|online`. Nobody on the network can command the servo,
so the worst Manipulate attack is fake data, not a physical action.

### Threats (4.1.2) and the four requirements (4.1.3)

| Group | Example against SmartBin | Requirement | Main defence here |
|---|---|---|---|
| Capture | Sniffing MQTT on the Wi-Fi to read events and the MQTT password | Confidentiality | TLS on 8883 (opt-in) |
| Disrupt | Flooding the broker, unplugging a Station | Availability | QoS 1 + on-board event buffer, retained `online` + Last Will, broker queue of 10,000 |
| Manipulate | A fake Station reports "full" so a truck is sent for nothing, or hides a full bin | Integrity, Authenticity | Per-Station certificate + topic ACL; payload validation in `backend/src/contract.js` |

## 2. OWASP IoT Top 10 – 2018 review

| Item | Finding before this review | Severity | What we did | Status |
|---|---|---|---|---|
| I1 Weak/hardcoded passwords | Broker, dashboard and MongoDB all accepted anyone when `.env` was left empty, and the bench `.env` was empty. The single MQTT password was compiled into every Station | High | Station identity moved to its own certificate (no shared password in the TLS firmware). The broker now refuses to start with certificates but no password. The dashboard locks an address out after 8 wrong passwords in 5 minutes | **Done** for code. **Set the passwords in `.env` before the demo** |
| I2 Insecure network services | MQTT 1883 open on the LAN, unencrypted | High | 8883 with TLS; `MQTT_PLAIN_BIND=127.0.0.1` keeps 1883 to this machine. Backend 3000 is bound to 127.0.0.1; MongoDB is not published at all | **Opt-in** (TLS), **Done** (backend, DB) |
| I3 Insecure ecosystem interfaces | API open without `DASHBOARD_PASSWORD` | Medium | Login with HMAC-signed, HttpOnly, SameSite=Strict session cookie (a stateless signed token, same idea as the JWT in 4.4.1); constant-time password check; lockout; failed and blocked logins are now logged; strict CSP and anti-framing headers in nginx | **Done**. One role only, no 2FA: see residual risks |
| I4 No secure update | No OTA at all: firmware is flashed over USB only | Low today | Not having OTA closes the remote firmware-injection path (4.2.6). Signed OTA with anti-rollback is the plan if Stations are deployed | **N/A** for the prototype |
| I5 Outdated components | Versions are pinned (`espressif32@6.13.0`, `eclipse-mosquitto:2.0`, `mongo:7`, npm lockfiles) | Low | Pinned versions act as a small software bill of materials | **Done** (no update schedule yet) |
| I6 Privacy | The camera sees the tray; the backend stores only labels, fill levels and times, never images | Low | Data minimisation by design; `RETENTION_DAYS` deletes old events | **Done**. Set `RETENTION_DAYS` |
| I7 Insecure transfer/storage | MQTT in plain text on the Wi-Fi, password visible in the CONNECT packet | High | MQTT over TLS 1.2, mutual authentication, internal CA (section 4) | **Opt-in**, tested 9/9 |
| I8 Device management | No inventory of Stations | Medium | Each Station has a certificate whose CN is its `STATION_ID`, valid 825 days; `infra/certs` is the inventory. The dashboard shows each Station's online state (Last Will) | **Partly done**: no revocation list yet |
| I9 Insecure defaults | Empty `.env` meant an open broker | Medium | The broker prints a warning when open; TLS cannot run open; `.env.example` explains every security setting | **Done** in code; the default stays open for bench work |
| I10 Physical hardening | Boards inside the bin, USB reachable; Wi-Fi key and device key readable from flash | Medium | Each Station has its own key, so one stolen board exposes only itself and the ACL limits it to its own topics | **Not done**: flash encryption / secure boot burn eFuses (4.4.4.3), which the course does not ask for |

## 3. What the tests prove

Security testing has to show what the system refuses, not only what it accepts (4.4.3.4).
We ran these against the real `infra/mosquitto/entrypoint.sh` in an `eclipse-mosquitto:2.0`
container with a CA, a broker certificate, two Station certificates and a rogue CA.
Result: **9 passed, 0 failed**. Run it again any time with `tools/certs/test-broker.sh`
(Docker needed; it uses throwaway certificates and leaves nothing behind).

| # | Scenario | Expected | Result |
|---|---|---|---|
| 1 | Station sb-01, its own certificate, its own topic, 8883 | Accepted | Accepted |
| 2 | No client certificate on 8883 | Refused | Refused (`peer did not return a certificate`) |
| 3 | Certificate from a rogue CA that claims CN=sb-01 | Refused | Refused (`certificate verify failed`) |
| 4 | sb-01 publishes to `smartbin/sb-02/event` | Dropped | Dropped by the ACL |
| 5 | sb-01 subscribes to `smartbin/#` | Nothing received | Nothing received |
| 6 | Station meets a broker it cannot verify (rogue server, 4.2.2) | Refused | Refused (`unknown ca`) |
| 7 | Plain 1883 with no password | Refused | `not authorised` |
| 8 | Plain 1883 with a wrong password | Refused | `not authorised` |
| 9 | Backend account on 1883 | Accepted | Accepted |

Mosquitto answers a refused publish or subscribe with "ok" and then drops it, so a client
learns nothing about which topics exist. That is why 4 and 5 are judged by what is delivered.
The broker log keeps a line for each refusal (`log_type information` is now on).

Backend: `npm test` passes (48 pass, 2 skipped without MongoDB), including a new check that
each failed and blocked login is logged and the password never appears in the log.

## 4. Turning on TLS

1. In `.env`, set `MQTT_USERNAME` and `MQTT_PASSWORD` (the backend's account).
2. Make the certificates. In Git Bash, from the repo root: `tools/certs/make-certs.sh`. It reads
   `MQTT_HOST` and `STATION_ID` from `.env`. For more Stations: `tools/certs/make-certs.sh 192.168.1.10 sb-01 sb-02`.
3. In `.env`, set `MQTT_TLS=1`. Set `MQTT_PLAIN_BIND=127.0.0.1` once every Station uses TLS.
4. `docker compose up -d` (the broker log says `TLS port 8883 on`), then rebuild and flash the
   DevKit: `cd firmware/devkit && pio run -t upload`. The serial log waits for NTP time, then connects.

Things that break TLS on an ESP32 (4.4.3.6), and how this code avoids them:

- `setInsecure()` is never called: the Station checks the broker against `ca.crt`.
- No handshake before NTP time: the network task waits for a real clock first.
- The broker certificate's SAN holds `MQTT_HOST`. If the laptop's IP changes, delete
  `infra/certs/server.*` and run the script again.
- No key in the repository: `infra/certs/*` is git-ignored. The firmware header is generated
  into `.pio/build`.

To roll back, set `MQTT_TLS=` (empty) and reflash. The broker keeps 1883 working alongside 8883.

### Before/after capture for the report (4.4.3.7)

Use Wireshark on the laptop's Wi-Fi interface. Filter `tcp.port == 1883`, drop a piece of waste,
then Follow TCP Stream: the topic, the JSON and the password in CONNECT are readable. Switch to
TLS, filter `tcp.port == 8883`, repeat: only the handshake and encrypted records. Save both
screenshots as evidence.

## 5. Handover checklist (4.5.5)

| # | Item | Status | Evidence / reason |
|---|---|---|---|
| 1 | Default passwords changed on every component | **To do before demo** | Code refuses nothing yet if `.env` is empty: fill `MQTT_*`, `DASHBOARD_PASSWORD`, `SESSION_SECRET`, `MONGO_*`, `CAPTURE_TOKEN` |
| 2 | Each device has its own identity | Opt-in | One certificate per Station, CN = `STATION_ID`; ACL pattern `smartbin/%u/...` |
| 3 | Encryption on every channel leaving the machine | Opt-in | 8883 + `MQTT_PLAIN_BIND=127.0.0.1`. Web 8080 is still HTTP: see residual risks |
| 4 | Devices verify the server certificate | Done (TLS build) | `wifi.setCACert`, no `setInsecure` in `firmware/devkit/src/network.cpp`; test 6 |
| 5 | No secrets in source or repository | Done | `.env`, `*.key`, `infra/certs/*` git-ignored; credentials enter only at build time |
| 6 | API has authentication and authorisation; units isolated | Partly | Login on every `/api` route except health. Single team, single role: no cross-unit data to isolate |
| 7 | Unneeded ports and services closed | Done | MongoDB unpublished, backend on 127.0.0.1, Station has no listening port (only the separate `capture` data-collection build, which needs `CAPTURE_TOKEN` set to be protected) |
| 8 | Firmware update with signature check and rollback | N/A | No OTA: USB flashing only |
| 9 | Asset inventory | Partly | `infra/certs` lists every Station certificate with its dates; dashboard lists Stations and their online state |
| 10 | Access and admin actions logged | Done | Broker connects and refusals; backend failed and blocked logins |
| 11 | Retention period and deletion defined | Done | `RETENTION_DAYS` (30–3650) with a MongoDB TTL index |
| 12 | Legal basis for personal data | Done | No personal data stored: no images, no user accounts, only waste labels and fill levels |

## 6. Residual risks, ranked by severity × cost (4.3.3)

| Risk | Severity | Cost to fix | Plan |
|---|---|---|---|
| `.env` security settings left empty on the demo laptop | High | Very low | Fill them (checklist item 1) |
| Dashboard over plain HTTP on the LAN: the password and cookie can be sniffed | Medium | Low | HTTPS in nginx with a certificate from the same internal CA |
| No certificate revocation: a lost Station stays trusted until expiry | Medium | Low | Mosquitto `crlfile` with a CRL from the internal CA |
| Station key and Wi-Fi password readable from flash | Medium | Medium, irreversible | Flash encryption + secure boot on production boards (key protection level 2, 4.4.4.5) |
| Single shared dashboard password, no roles, no 2FA | Low | Medium | Per-user accounts, operator/admin roles, TOTP for admin (4.4.2) |
| Bench `.env` defaults open | Low | Very low | Keep the warning; make TLS the default once every board is reflashed |

## 7. Standards and law

- **ETSI EN 303 645**. Met: 5.1 no universal default password (per-Station certificates; TLS
  cannot start without a password), 5.5 communicate securely (TLS opt-in), 5.6 minimise exposed
  surfaces, 5.8 personal data, 5.9 resilience to outages (event buffer, QoS 1), 5.13 input
  validation. Open: 5.3 updates (no OTA), 5.7 software integrity (no secure boot).
- **NIST IR 8259A**. Device identification (certificate CN), configuration only through a
  rebuild by the team, data protection (TLS), logical access (Station has no open port, ACL),
  state awareness (`online` + Last Will). Software update: not available (USB only).
- **Vietnam**. Under the Personal Data Protection Law 2025 (in force 01/01/2026), SmartBin
  stores no personal data: no images and no user accounts. If photos for the dataset are taken
  in public, people must not appear in them, or consent is needed. Under the Law on Cybersecurity
  116/2025/QH15 (from 01/07/2026), a city deployment would need a security-level classification
  and incident reporting.
