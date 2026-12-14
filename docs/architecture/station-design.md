---
status: draft (awaiting the hardware/firmware owner's final confirmation)
---

# Station design (hardware + firmware), v1

This page is a one-page map of the decisions taken on 2026-12-09. The details live in the files it links to; terms are defined in `GLOSSARY.md`.

## Boards and power

- **Two boards** (`docs/adr/0002-two-boards-linked-by-uart.md`).
  - The ESP32-S3 + OV3660 board only classifies.
  - The ESP32 DevKit conducts every Sort event and is the only board on the network.
- **Mains power** through one certified 5 V ≥ 5 A adapter (`docs/adr/0001-mains-power-for-prototype.md`).
  - The servo branch and the board branch are wired separately.
  - All grounds are common.
  - 1000 µF capacitors sit near the servos.
  - Servos are never powered from an ESP32 pin or from USB.
- **Mechanism:** a pan–tilt Tray over three Compartments in a hexagonal cardboard body (`docs/hardware/smartbin-v1-drawings-assembly.html`). This is pending the learner's build trial.
- The **DevKit pin map** and the wiring steps are being worked out in a separate wiring session. The pin map will go in `docs/hardware/wiring.md`.

## Sort event (owned by the DevKit)

1. The IR sensor sees an Item on the Tray.
2. The DevKit sends a classify request over UART.
   - If there is no reply within 2 s, it retries once.
   - If there is still no reply, the outcome is **Rejected** with `no_label`.
3. If the Label's Compartment is **Full** (≥ 90%), the outcome is **Rejected** with `full`. The buzzer sounds and that Compartment's LED lights.
4. Otherwise the DevKit pans, tilts and returns the Tray. The outcome is **Sorted**.
5. The DevKit reports the outcome. After a Rejected outcome, no new Sort event starts until the Tray is empty.

Target: the sort starts ≤ 3 s after the Item is placed. Inference has a budget of ≤ 1 s of that.

## Fill level

- The three HC-SR04 sensors fire one after another. Each reading is the median of 5 samples.
- No measurement is taken while a servo moves.
- The empty distance of each Compartment is calibrated with button 1 and stored in NVS.

## Firmware structure (DevKit)

- Arduino framework on PlatformIO.
- **Two FreeRTOS tasks joined by a queue:**
  - The **sorting task** runs on core 1 and never calls network code.
  - The **network task** runs on core 0 and handles Wi-Fi and MQTT.
- Rationale: the usual MQTT client blocks for seconds while reconnecting. Sorting must keep working when the network is down, as ADR-0002 requires.
- The queue doubles as the offline buffer: up to 50 events in RAM, re-sent on reconnect, lost on power loss. Nothing is written to flash, so flash does not wear.
- **Configuration** (Wi-Fi SSID and password, station ID, broker address) comes from `.env` at build time. `.env` is git-ignored; `.env.example` holds placeholders. There is no on-device configuration portal.
- **No OTA.** Firmware is flashed over USB only.

## Telemetry

See `docs/contracts/mqtt.md`:
- **events:** QoS 1, possibly duplicated, deduplicated by `eventId`;
- **fill:** sent once on connect, then only on a change of ≥ 5 points from the last value sent, or when a Compartment becomes or stops being Full;
- **online:** sent through the Last Will.

## LCD1602

The LCD is ASCII only, so all messages are without Vietnamese diacritics. A `*` in the top-right corner means offline.

| State | Line 1 | Line 2 |
|---|---|---|
| Idle | `Moi bo rac` | `A42 B10 C91%` |
| Classifying | `Dang nhan dien` | `...` |
| Sorted | `-> Tai che` | `Cam on!` |
| Rejected (full) | `Ngan Huu co day` | `Lay rac ra` |
| Rejected (no_label) | `Loi nhan dien` | `Lay rac ra` |

## Plan and AI fallback

See `docs/hardware/build-plan.md`:
- build order, with a fake camera board so that hardware work does not wait for AI work;
- AI checkpoint on 2026-12-20 (≤ 1 s and ≥ 70% on 30 real Items);
- plan B if the checkpoint fails: laptop inference behind the same UART contract.

## Open

- **Q16, edge AI:** in a separate session. This includes the UART message format and the meaning of the two buttons. A draft of the UART message format is in `docs/contracts/uart.md`, awaiting review.
- **Q17/Q18, mechanics and cardboard body:** waiting for the build trial.
- **Wiring and pin map:** in a separate session.
