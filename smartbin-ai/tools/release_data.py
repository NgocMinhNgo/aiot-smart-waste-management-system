"""Build the release dataset from a verified SmartBin ready-v4 folder."""
import argparse
from collections import Counter, defaultdict
from concurrent.futures import ThreadPoolExecutor
from itertools import combinations
from pathlib import Path
import re
import shutil

import numpy as np
from PIL import Image

from smartbin import LABELS
from smartbin.data import fingerprints, load_split, near_pairs, safe_path, sha256, write_csv, write_json

SPLITS = ("train", "validation", "test")
TARGET = (0.70, 0.15, 0.15)


def pack_scene(row):
    return row["original_asset"].split("#", 1)[0]


def probes(row):
    match = re.search(r"_Probe([0-9]+(?:_[0-9]+)*)", pack_scene(row))
    if not match:
        raise ValueError(f"Missing PackWISE probe identifiers: {row['original_asset']}")
    return tuple(int(value) for value in match[1].split("_"))


def block(first, last, left, right):
    if last < left:
        return 0
    if first > left + 1 and last < right:
        return 1
    if first > right + 1:
        return 2
    return None


def choose_boundaries(rows):
    spans = Counter((min(p), max(p)) for p in map(probes, rows))

    def cost(cuts):
        kept = [0] * 3
        for (first, last), count in spans.items():
            index = block(first, last, *cuts)
            if index is not None:
                kept[index] += count
        total = sum(kept)
        penalty = (len(rows) - total) * 0.5
        return penalty + sum(abs(count - total * ratio) for count, ratio in zip(kept, TARGET))

    return min(combinations(range(2, max(last for _, last in spans) - 1), 2), key=cost)


def build(base, out):
    rows = load_split(base / "split.csv", base, verify=False)
    if len(rows) != len({r["sha256"] for r in rows}):
        raise ValueError("Expected a v4 release without exact duplicates")
    paths = {r["path"]: safe_path(base, r["path"]) for r in rows}
    fieldnames = tuple(rows[0])
    pack = [row for row in rows if row["source"] == "PackWISE"]
    cuts = choose_boundaries(pack)
    excluded = {}
    for row in pack:
        codes = probes(row)
        index = block(min(codes), max(codes), *cuts)
        if index is None:
            excluded[pack_scene(row)] = "Boundary scene or buffered probe"
        else:
            row["split"] = SPLITS[index]
            row["group"] = "packwise-probe-block-" + SPLITS[index]
    usable = [r for r in rows if r["source"] != "PackWISE" or pack_scene(r) not in excluded]

    def inspect(row):
        path = paths[row["path"]]
        digest, dhash = fingerprints(path)
        if digest != row["sha256"]:
            raise ValueError(f"Input checksum mismatch: {path}")
        with Image.open(path) as image:
            if (image.format, image.mode, image.size) != ("JPEG", "RGB", (320, 320)):
                raise ValueError(f"Unexpected image format: {path}")
            thumbnail = np.asarray(image.resize((16, 16)), dtype=np.int16)
        return row["path"], dhash, thumbnail

    thumbnails = {}
    by_path = {row["path"]: row for row in usable}
    with ThreadPoolExecutor(max_workers=12) as pool:
        for index, (path, dhash, thumbnail) in enumerate(pool.map(inspect, usable), 1):
            by_path[path]["dhash"] = dhash
            thumbnails[path] = thumbnail
            if index % 5000 == 0:
                print("Checked input images:", index, flush=True)

    for pair in near_pairs(usable):
        a, b = (by_path[pair[key]] for key in ("path_a", "path_b"))
        if a["split"] == b["split"]:
            continue
        if np.abs(thumbnails[a["path"]] - thumbnails[b["path"]]).mean() > 8:
            continue
        changed = [r for r in (a, b) if r["source"] == "PackWISE"]
        if not changed:
            raise ValueError(f"Existing non-PackWISE split has a near duplicate: {pair}")
        for row in changed:
            excluded.setdefault(pack_scene(row), "Cross-split near-duplicate scene")

    selected = [r for r in usable if r["source"] != "PackWISE" or pack_scene(r) not in excluded]
    splits_by_probe, splits_by_scene = defaultdict(set), defaultdict(set)
    for row in selected:
        if row["source"] == "PackWISE":
            splits_by_scene[pack_scene(row)].add(row["split"])
            for p in probes(row):
                splits_by_probe[p].add(row["split"])
    if any(len(values) != 1 for values in (*splits_by_probe.values(), *splits_by_scene.values())):
        raise ValueError("PackWISE probe or scene crosses a split")
    counts = Counter((r["source"], r["split"], r["label"]) for r in selected)
    by_label = Counter((r["split"], r["label"]) for r in selected)
    if not all(by_label[s, label] for s in SPLITS for label in LABELS):
        raise ValueError("A split is missing a label")

    image_dir = out / "images"
    image_dir.mkdir(parents=True, exist_ok=False)

    def copy(row):
        path = image_dir / row["path"]
        path.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(paths[row["path"]], path)

    with ThreadPoolExecutor(max_workers=12) as pool:
        for index, _ in enumerate(pool.map(copy, selected), 1):
            if index % 5000 == 0:
                print("Copied release images:", index, flush=True)

    for source in sorted({r["source"] for r in selected}):
        shutil.copyfile(base / source / "SOURCE.md", image_dir / source / "SOURCE.md")

    write_csv(out / "split.csv", selected, fieldnames)
    write_csv(out / "packwise-exclusions.csv",
              ({"scene": scene, "reason": reason} for scene, reason in sorted(excluded.items())),
              ("scene", "reason"))
    summary = {"total": len(selected), "manifest_sha256": sha256(out / "split.csv"),
               "input_manifest_sha256": sha256(base / "split.csv"),
               "packwise_boundaries": list(cuts), "packwise_excluded_scenes": len(excluded),
               "packwise_excluded_images": len(rows) - len(selected),
               "counts": [dict(source=source, split=split, label=label, count=count)
                          for (source, split, label), count in sorted(counts.items())]}
    write_json(out / "summary.json", summary)
    print(summary, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    build(args.base, args.out)
