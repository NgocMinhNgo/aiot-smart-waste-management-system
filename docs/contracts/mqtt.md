---
status: draft (proposed by hardware/firmware, awaiting backend review)
---

# MQTT contract: Station → backend

The Station is the DevKit firmware; the backend is the Express service that writes to MongoDB. Terms (Station, Compartment, Label, Sort event, Sort outcome, Fill level, Full) are defined in `GLOSSARY.md`.

All payloads are UTF-8 JSON. `{stationId}` is a short fixed ID per Station, e.g. `sb-01`.

## Topics

| Topic | When it is sent | QoS | Retained |
|---|---|---|---|
| `smartbin/{stationId}/event` | Once per finished Sort event | 1 | no |
| `smartbin/{stationId}/fill` | See "When fill is sent" below | 1 | yes |
| `smartbin/{stationId}/online` | `true` on connect; `false` by the broker as Last Will when the Station drops | 1 | yes |

## `event`

```json
{ "eventId": "17-42", "label": "recyclable", "confidence": 0.87,
  "outcome": "rejected", "reason": "full", "ts": 1765263600 }
```

- `eventId`: `"<bootCount>-<seq>"`. It is unique per Station, including across reboots.
- `label`: one of `organic`, `recyclable`, `non_recyclable`. Each Compartment holds exactly one Label, so the Label also names the Compartment.
- `outcome`: `sorted` or `rejected`. `reason` is present only when `outcome` is `rejected`:
  - `full`: the target Compartment is Full.
  - `no_label`: the camera board did not answer within 2 s, even after one retry. `label` and `confidence` are omitted.
- `ts`: Unix time in seconds. It is **omitted** when the Station clock has never been synced by NTP. In that case the backend uses its own receive time, which can be late for events sent after an outage.
- **Duplicates are possible.** QoS 1 delivers at least once, and events buffered offline are re-sent. The backend must ignore a second message with the same (`stationId`, `eventId`).

## `fill`

```json
{ "organic": 42, "recyclable": 10, "non_recyclable": 91, "ts": 1765263600 }
```

- Each value is an integer percentage from 0 to 100. A value is `null` when that Compartment's sensor gave no valid reading.
- A Compartment is Full at 90 or more. The backend should use the same threshold.

### When fill is sent

- After connecting or reconnecting, the Station sends one `fill` message with all three values.
- After that, it sends a `fill` message only when one of these is true for a Compartment, compared with **the last value sent**:
  - its value differs by 5 points or more;
  - its value becomes or stops being `null`;
  - it becomes or stops being Full. Without this rule a Compartment could rise from 87 to 90, start rejecting Items, and still be shown as 87 and not Full.
- No periodic sending. The `online` topic tells whether the Station is alive; an unchanged Fill level is reported once, not every minute.

## Offline behaviour

Sorting continues without the network (ADR-0002). Up to 50 finished events are kept in RAM and sent after reconnecting; the oldest is dropped when the buffer is full. Buffered events are lost if the Station loses power. `fill` is not buffered; the latest values are sent after reconnecting.
