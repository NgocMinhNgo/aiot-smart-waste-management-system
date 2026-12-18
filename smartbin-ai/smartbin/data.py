"""Archive inspection, label review and grouped splits."""
import argparse
import csv
import hashlib
import json
import shutil
import tempfile
import zipfile
from collections import Counter, defaultdict
from pathlib import Path, PurePosixPath

from PIL import Image, ImageOps

from . import LABELS

FIELDS = ("path", "source", "source_label", "item_type", "object_id", "session_id", "bucket",
          "suggested_label", "decision", "label", "reason", "duplicate_group")
NEAR_FIELDS = ("path_a", "path_b", "distance", "decision")
# The reject test set: photos that show no single Item. Kept apart from the three Labels.
REJECT_KINDS = ("empty", "multiple", "hand", "unknown")
REJECT_FIELDS = ("path", "session_id", "bucket", "kind", "note")
SPLIT_FIELDS = (*FIELDS, "sha256", "group", "split")
SUFFIXES = {".jpg", ".jpeg", ".png"}
SOURCES = Path(__file__).resolve().parents[1] / "data" / "sources.json"


def read_csv(path):
    with Path(path).open(encoding="utf-8-sig", newline="") as stream:
        return list(csv.DictReader(stream))


def write_csv(path, rows, fields):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("x", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=fields, extrasaction="ignore")
        writer.writeheader()
        writer.writerows(rows)


def write_json(path, value):
    Path(path).write_text(json.dumps(value, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


def sha256(path):
    with Path(path).open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def safe_path(root, relative):
    if not relative or "\\" in relative or ":" in relative:
        raise ValueError(f"Use a relative POSIX path: {relative!r}")
    parts = PurePosixPath(relative)
    if parts.is_absolute() or ".." in parts.parts or not parts.parts:
        raise ValueError(f"Invalid path: {relative!r}")
    path = root.joinpath(*parts.parts).resolve()
    if not path.is_relative_to(root.resolve()):
        raise ValueError(f"Path outside dataset root: {relative}")
    return path


def scan_archive(source, archive, root):
    if not SOURCES.is_file():
        raise ValueError(
            f"{SOURCES} is missing. It lists, per source, the expected image count of each folder, "
            "the suggested labels, the canonical URL, the reference and the license. It is kept "
            "with the source working directory, outside Git; ask the data owner for it.")
    spec = json.loads(SOURCES.read_text(encoding="utf-8"))[source]
    root.mkdir(parents=True, exist_ok=True)
    destination = root / source
    if destination.exists():
        raise ValueError(f"Destination already exists: {destination}")

    entries = {}
    counts = Counter()
    with zipfile.ZipFile(archive) as bundle:
        for member in bundle.infolist():
            parts = PurePosixPath(member.filename).parts
            if member.is_dir() or "__MACOSX" in parts or PurePosixPath(member.filename).suffix.lower() not in SUFFIXES:
                continue
            if len(parts) < 2 or parts[-2] not in spec["expected"]:
                raise ValueError(f"Unexpected image in archive: {member.filename}")
            label, filename = parts[-2:]
            relative = f"{label}/{filename}"
            safe_path(destination, relative)
            key = relative.casefold()
            if key in entries:
                raise ValueError(f"Duplicate archive name: {relative}")
            entries[key] = (relative, member, label)
            counts[label] += 1
        if dict(counts) != spec["expected"]:
            raise ValueError(f"Archive counts differ: observed={dict(counts)}, expected={spec['expected']}")
        rows = []
        with tempfile.TemporaryDirectory(prefix=".import-", dir=root) as temporary:
            stage = Path(temporary) / source
            for relative, member, label in sorted(entries.values()):
                output = safe_path(stage, relative)
                output.parent.mkdir(parents=True, exist_ok=True)
                with bundle.open(member) as incoming, output.open("xb") as stream:
                    shutil.copyfileobj(incoming, stream)
                rows.append({
                    "path": f"{source}/{relative}", "source": source, "source_label": label,
                    "bucket": "dev", "suggested_label": spec["suggestions"].get(label, ""),
                })
            stage.rename(destination)
    meta = {
        "source": source, "archive": archive.name, "archive_sha256": sha256(archive),
        "canonical_url": spec["url"], "reference": spec["reference"], "license": spec["license"],
        "observed_counts": dict(counts), "total": sum(counts.values()),
    }
    return rows, meta


def fingerprints(path):
    with Image.open(path) as image:
        pixels = ImageOps.exif_transpose(image).convert("L").resize((9, 8), Image.Resampling.BILINEAR)
        values = list(pixels.get_flattened_data())
    dhash = 0
    for row in range(8):
        for col in range(8):
            index = row * 9 + col
            dhash = (dhash << 1) | int(values[index] > values[index + 1])
    return sha256(path), dhash


def reviewed(rows, root):
    included = []
    seen = set()
    for raw in rows:
        row = {field: (raw.get(field) or "").strip() for field in FIELDS}
        path = row["path"]
        physical = safe_path(root, path)
        row["path"] = physical.relative_to(root.resolve()).as_posix()
        key = row["path"].casefold()
        if key in seen:
            raise ValueError(f"Duplicate manifest path: {path}")
        seen.add(key)
        if not row["reason"] or row["decision"] not in {"include", "exclude"}:
            raise ValueError(f"{path}: complete decision and reason")
        if row["decision"] == "exclude":
            continue
        if not row["source"] or not row["source_label"] or row["label"] not in LABELS:
            raise ValueError(f"{path}: missing provenance or invalid label")
        if row["bucket"] not in {"dev", "real_validation", "real_test", "source_holdout"}:
            raise ValueError(f"{path}: invalid bucket")
        if row["bucket"].startswith("real_") and row["source"] != "tray":
            raise ValueError(f"{path}: real holdouts must use tray images")
        if row["source"] == "tray" and not (row["object_id"] and row["session_id"]):
            raise ValueError(f"{path}: tray requires object_id and session_id")
        if row["source"] == "tray" and row["bucket"] == "source_holdout":
            raise ValueError(f"{path}: use real_validation or real_test for tray holdout")
        row["sha256"], row["dhash"] = fingerprints(physical)
        included.append(row)
    if not included:
        raise ValueError("No reviewed images included")
    return sorted(included, key=lambda row: row["path"])


def near_pairs(rows):
    # With four differing bits, at least one of these five segments is unchanged.
    buckets = defaultdict(list)
    for index, row in enumerate(rows):
        bits = row["dhash"]
        candidates = set()
        for segment, width in enumerate((13, 13, 13, 13, 12)):
            key = (segment, (bits >> (segment * 13)) & ((1 << width) - 1))
            candidates.update(buckets[key])
            buckets[key].append(index)
        for prior in sorted(candidates):
            other = rows[prior]
            distance = (bits ^ other["dhash"]).bit_count()
            if distance <= 4 and row["sha256"] != other["sha256"]:
                yield dict(path_a=other["path"], path_b=row["path"], distance=distance, decision="")


def dev_split(rows, seed):
    from sklearn.model_selection import GroupShuffleSplit

    groups = [row["group"] for row in rows]
    if len(set(groups)) < 2 or set(row["label"] for row in rows) != set(LABELS):
        raise ValueError("Dev needs all three labels and multiple independent groups")
    totals = Counter(row["label"] for row in rows)
    source_totals = Counter(row["source"] for row in rows)
    best = None
    for _, val in GroupShuffleSplit(n_splits=256, test_size=0.2, random_state=seed).split(rows, groups=groups):
        counts = Counter(rows[i]["label"] for i in val)
        if any(not 0 < counts[label] < totals[label] for label in LABELS):
            continue
        sources = Counter(rows[i]["source"] for i in val)
        score = sum(abs(counts[label] / totals[label] - 0.2) for label in LABELS)
        score += 0.25 * sum(abs(sources[key] / count - 0.2) for key, count in source_totals.items())
        if best is None or score < best[0]:
            best = score, set(val)
    if best is None:
        raise ValueError("No grouped dev split covers all labels. Collect more independent groups.")
    for i, row in enumerate(rows):
        row["split"] = "validation" if i in best[1] else "train"


def build_split(rows, root, seed=42, allow_unreviewed_near=False, near_review=()):
    rows = reviewed(rows, root)
    sources = defaultdict(set)
    parent = list(range(len(rows)))

    def find(index):
        while parent[index] != index:
            parent[index] = parent[parent[index]]
            index = parent[index]
        return index

    def join(left, right):
        left, right = sorted((find(left), find(right)))
        parent[right] = left

    first = {}
    indices = {}
    for index, row in enumerate(rows):
        indices[row["path"]] = index
        source = row["source"]
        sources[source].add(row["bucket"])
        keys = (
            ("object", source, row["object_id"]), ("session", source, row["session_id"]),
            ("dup", "", row["duplicate_group"]), ("sha", "", row["sha256"]),
        )
        for key in keys:
            if key[-1]:
                join(index, first.setdefault(key, index))
    if any("source_holdout" in buckets and len(buckets) > 1 for buckets in sources.values()):
        raise ValueError("A source_holdout source must be held out in its entirety")

    def check_buckets():
        buckets = defaultdict(set)
        for index, row in enumerate(rows):
            buckets[find(index)].add(row["bucket"])
        if any(len(values) > 1 for values in buckets.values()):
            raise ValueError("An object/session/duplicate group crosses split buckets")

    check_buckets()
    near = {}
    for row in near_review:
        pair = tuple(sorted((row["path_a"], row["path_b"])))
        if pair in near or row["decision"] not in {"duplicate", "distinct"}:
            raise ValueError(f"Complete one 'duplicate' or 'distinct' decision per near pair: {pair}")
        near[pair] = row["decision"]
        if near[pair] == "duplicate" and all(path in indices for path in pair):
            join(*(indices[path] for path in pair))
    unresolved = 0
    for pair in near_pairs(rows):
        left, right = pair["path_a"], pair["path_b"]
        if find(indices[left]) != find(indices[right]) and (left, right) not in near:
            unresolved += 1
    if unresolved and not allow_unreviewed_near:
        raise ValueError(f"{unresolved} near pairs need review (run the near command)")
    check_buckets()

    labels_by_duplicate = {}
    kept = []
    exact = set()
    for index, row in enumerate(rows):
        digest = row["sha256"]
        if labels_by_duplicate.setdefault(digest, row["label"]) != row["label"]:
            raise ValueError(f"Exact duplicate with conflicting labels: {row['path']}")
        if digest not in exact:
            exact.add(digest)
            row["group"] = f"g{find(index):07}"
            row["split"] = row["bucket"]
            kept.append(row)

    development = [row for row in kept if row["bucket"] == "dev"]
    if development:
        dev_split(development, seed)
    for split in ("real_validation", "real_test"):
        present = {row["label"] for row in kept if row["split"] == split}
        if present and present != set(LABELS):
            raise ValueError(f"{split} needs independent examples of all three classes")
    return kept


def load_split(path, root, verify=True):
    rows = read_csv(path)
    if not rows:
        raise ValueError("Empty split manifest")
    memberships = {}
    for row in rows:
        if row["label"] not in LABELS or row["split"] not in {
            "train", "validation", "test", "real_validation", "real_test", "source_holdout"
        }:
            raise ValueError(f"Invalid row: {row}")
        for field in ("group", "sha256"):
            if not row[field] or memberships.setdefault((field, row[field]), row["split"]) != row["split"]:
                raise ValueError(f"{field} crosses split boundaries")
        physical = safe_path(root, row["path"])
        if verify and sha256(physical) != row["sha256"]:
            raise ValueError(f"Image changed after audit: {row['path']}")
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path("data/raw"))
    commands = parser.add_subparsers(dest="command", required=True)
    scan = commands.add_parser("archive")
    scan.add_argument("source", choices=("realwaste", "trashnet"))
    scan.add_argument("archive", type=Path)
    scan.add_argument("--out", type=Path, required=True)
    for command in ("near", "split"):
        sub = commands.add_parser(command)
        sub.add_argument("manifests", type=Path, nargs="+")
        sub.add_argument("--out", type=Path, required=True)
        if command == "split":
            sub.add_argument("--near-review", type=Path)
            sub.add_argument("--seed", type=int, default=42)
    args = parser.parse_args()
    if args.out.exists():
        raise SystemExit(f"Output already exists: {args.out}")
    if args.command == "archive":
        metadata = args.out.with_suffix(".json")
        if metadata.exists():
            raise SystemExit(f"Output already exists: {metadata}")
        try:
            rows, meta = scan_archive(args.source, args.archive, args.root)
        except ValueError as error:
            raise SystemExit(str(error)) from error
        write_csv(args.out, rows, FIELDS)
        write_json(metadata, meta)
        print(json.dumps(meta, ensure_ascii=False))
        return
    rows = [row for path in args.manifests for row in read_csv(path)]
    if args.command == "near":
        write_csv(args.out, near_pairs(reviewed(rows, args.root)), NEAR_FIELDS)
        return
    result = build_split(rows, args.root, seed=args.seed,
                         near_review=read_csv(args.near_review) if args.near_review else ())
    write_csv(args.out, result, SPLIT_FIELDS)
    audit = Counter((row["split"], row["source"], row["label"]) for row in result)
    print(json.dumps({"seed": args.seed, "sha256": sha256(args.out),
                      "counts": {" / ".join(key): val for key, val in sorted(audit.items())}}, indent=2))


if __name__ == "__main__":
    main()
