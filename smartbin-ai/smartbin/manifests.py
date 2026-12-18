"""Rebuild derived SmartBin manifests without copying image files."""
import argparse
import hashlib
from pathlib import Path
import csv
from collections import Counter


def read(path):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        return list(csv.DictReader(stream))


def build(data):
    base = data / "split.csv"
    if hashlib.sha256(base.read_bytes()).hexdigest() != "5e8751951f497e66e88013213a1cbffdd83de36022feacb69cc32192e7d6e65c":
        raise ValueError("Expected the frozen V2 split.csv")
    rows = {r["sha256"]: r for r in read(base)}

    def select(name, expected):
        keys = [r["sha256"] for r in read(data / (name + ".csv"))]
        if len(keys) != expected or len(set(keys)) != expected:
            raise ValueError(name)
        return [rows[k] for k in keys]

    dropped = {r["sha256"] for r in select("excluded-v3", 226)}
    v3 = [r for key, r in rows.items() if key not in dropped]
    v5 = select("tray-v5", 690)
    cal = select("calibration-v3", 192)
    if any(r["sha256"] in dropped for r in cal + v5):
        raise ValueError("Quarantined image in subset")
    if any(r["split"] != "train" for r in cal) or sorted(Counter(r["label"] for r in cal).values()) != [64]*3:
        raise ValueError("Invalid calibration set")
    return {"split-v3": v3, "split-tray-v5": v5, "calibration-v3": cal}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    # Resolve data/ from the package, so the check also works from the repo root.
    sets = build(Path(__file__).resolve().parents[1] / "data")
    if args.out:
        args.out.mkdir(parents=True, exist_ok=False)
    for name, rows in sets.items():
        print(name, len(rows), Counter(r["split"] for r in rows))
        if args.out:
            with (args.out / (name + ".csv")).open("x", encoding="utf-8", newline="") as f:
                writer = csv.DictWriter(f, fieldnames=list(rows[0]))
                writer.writeheader()
                writer.writerows(rows)
