---
status: draft (proposed with the first firmware implementation, awaiting the hardware/firmware and AI owners' review; answers the UART part of open question Q16 in `docs/architecture/station-design.md`)
---

# UART contract: DevKit ↔ camera board

The DevKit owns every Sort event and asks the camera board for a Label (`docs/adr/0002-two-boards-linked-by-uart.md`). This page fixes the bytes on the wire so that the two boards, the fake camera board of the build plan and the PC simulators can be built and tested apart. Terms are defined in `GLOSSARY.md`.

Reference implementations, kept identical by shared test frames:
- C++ for both boards: `firmware/lib/smartbin_core/src/sb_frame.*`
- Python for the bench: `tools/uart/smartbin_uart.py`

## Link

- 115200 baud, 8 data bits, no parity, 1 stop bit, no flow control, 3.3 V on both sides.
- Wiring is in `docs/hardware/wiring.md`: camera board GPIO21 (TX) → DevKit GPIO16 (RX2), camera board GPIO47 (RX) ← DevKit GPIO17 (TX2), common GND.

## Frame

```text
$<TYPE>[,<field>...]*<HH>\n
```

- ASCII text. `$` starts a frame and `\n` ends it. A `\r` before the `\n` is ignored.
- `<HH>` is two uppercase hex digits: the XOR of every byte between `$` and `*` (the NMEA 0183 checksum). Servo noise can flip a bit; a wrong Label would drop an Item into the wrong Compartment, so a frame with a bad checksum is dropped, never repaired.
- A frame is at most 96 bytes including `$`, `*HH` and `\n`.
- A receiver drops everything before a `$`, restarts on every `$`, and drops a frame that is too long, has a bad checksum, an unknown type, a wrong number of fields or an invalid field. It never answers a dropped frame.
- Fields never contain `$`, `*`, `,` or spaces.

| Field | Format |
|---|---|
| `eventId` | 1–23 characters from `0-9 A-Z a-z -`. The DevKit sends `<bootCount>-<seq>`, the same ID it later reports over MQTT. |
| `label` | `organic`, `recyclable` or `non_recyclable`. |
| `confidence` | Integer 0–1000: the confidence in per mille (870 means 0.870). No floating point on the wire. |
| `ms` | Integer 0–4294967295: milliseconds the camera board spent on this request, from the end of the `CLS` frame to the start of its answer. |
| `code`, `modelVersion` | 1–39 characters from `0-9 A-Z a-z _ . : @ + -`. |

## Messages

| Direction | Frame | Meaning |
|---|---|---|
| DevKit → camera | `$CLS,<eventId>` | Classify the Item that is on the Tray now. |
| camera → DevKit | `$RES,<eventId>,<label>,<confidence>,<ms>` | The Label for that request. |
| camera → DevKit | `$ERR,<eventId>,<code>` | This attempt failed. |
| DevKit → camera | `$PNG` | Are you there? Sent once after boot; optional later. |
| camera → DevKit | `$PON,<protocol>,<modelVersion>` | Answer to `PNG`. `protocol` is `1` for this page. |

Error codes: `camera` (no frame captured), `model` (decode, preprocessing or inference failed, or the model output was invalid), `busy` (another request is still running), `net` (plan B only: the laptop did not answer). A receiver treats an unknown code like the known ones.

Examples, with real checksums:

```text
$CLS,17-42*5D
$RES,17-42,recyclable,870,412*69
$ERR,17-42,camera*71
$PNG*59
$PON,1,baseline-v2-evalfix@da0fa2148eac*4C
```

## Rules

1. **One request at a time.** The DevKit sends `CLS` only when it is not waiting for an answer.
2. **Timeout and retry (DevKit).** The DevKit waits 2000 ms after sending `CLS`. Without a matching `RES` it sends the same `CLS` again, with the same `eventId`, once. Without a matching `RES` after the second 2000 ms, the Sort outcome is Rejected with `no_label`. The 2 s timeout is not the inference target: the camera board is expected to answer within 1 s (`docs/hardware/build-plan.md`).
3. **Errors.** An `ERR` for the current event ends that attempt at once. If the retry is still unused, the DevKit waits 200 ms and sends it.
4. **Stale answers (DevKit).** The DevKit uses only a `RES` whose `eventId` equals the event it is waiting on, and only the first one. Anything else is dropped: frames for another `eventId`, frames that arrive while it is not waiting, and a second `RES` for the same event. An Item is therefore moved at most once per Sort event.
5. **Same request, same answer (camera board).** The camera board remembers the last `eventId` it answered with `RES`, and that frame. A `CLS` with that `eventId` is answered with the stored frame, without a new photo. An `ERR` is not remembered, so a retry after an error takes a new photo.
6. **Busy.** A `CLS` with a new `eventId` that arrives while another request is running is answered with `ERR,<eventId>,busy`. A board that reads the UART only between requests may skip this: it then simply answers late, and rule 4 drops the answer.
7. **Nothing else.** The camera board never sends an unrequested frame. It knows nothing about Compartments, Fill level, servos or the network.

## Confidence threshold

The model always names one of the three Labels, and no reject threshold has been calibrated on the real Tray yet (`smartbin-ai/models/README.md`). The DevKit therefore accepts every `RES` by default. The build flag `SB_MIN_CONFIDENCE_PERMILLE` (default 0) lets the team turn a calibrated threshold on later: a `RES` below it ends the Sort event as Rejected with `no_label`, without a retry.

Open point for the MQTT contract: `no_label` then covers both "no answer" and "answer below the threshold", and the low-confidence Label is not reported. If the backend needs to tell them apart, `docs/contracts/mqtt.md` needs a new `reason`.

## Not covered

- The meaning of the two DevKit buttons (the other half of Q16).
- Sending images over this link. Plan B sends the JPEG from the camera board to the laptop over Wi-Fi and still answers the DevKit with the frames above.
