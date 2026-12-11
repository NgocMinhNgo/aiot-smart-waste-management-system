# SmartBin

A waste-sorting station that identifies each item a person drops in and routes it into the matching compartment, while reporting how full each compartment is.

## Language

### The physical station

**Station**:
One physical SmartBin unit: the tray, the camera, the sorting mechanism and three compartments, identified by a single station ID.
_Avoid_: bin, thùng, device (when you mean the whole unit)

**Compartment**:
One of the three containers inside a Station that collects items of a single Label.
_Avoid_: bin, ngăn rác, chamber

**Tray**:
The surface where an Item rests while it is being identified, before it is released into a Compartment.
_Avoid_: platform, lid, khay chụp

### Sorting

**Item**:
One piece of waste that a person places on the Tray.
_Avoid_: object, rác, trash

**Label**:
The destination class assigned to an Item: exactly one of `organic`, `recyclable`, `non_recyclable`.
_Avoid_: class, category, loại rác

**Sort event**:
The complete handling of one Item, from the moment it is detected on the Tray until it has dropped into a Compartment (or the attempt is abandoned).
_Avoid_: sorting, phân loại, classification (classification is only one step of it)

**Sort outcome**:
How a Sort event ended: **Sorted** (the Item dropped into the Compartment of its Label) or **Rejected** (the Item was kept on the Tray, for example because that Compartment is Full). Rejected Sort events are still reported.
_Avoid_: result, status, success/fail

**Rejected**:
A Sort outcome where the Item stays on the Tray. While a Rejected Item is on the Tray, the Station starts no new Sort event until the Tray is empty again.
_Avoid_: failed, error, từ chối (in code/telemetry)

### Monitoring

**Fill level**:
How full one Compartment is, as a percentage of its usable depth.
_Avoid_: fillPct of the bin, station fill, mức rác

**Full**:
A Compartment whose Fill level is 90% or more. A Full Compartment accepts no Item; a Sort event aimed at it ends Rejected.
_Avoid_: đầy (in code/telemetry), overflow, max
