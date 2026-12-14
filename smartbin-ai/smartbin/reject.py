"""Check what a frozen checkpoint does with photos that show no single Item.

The reject test set (data/tray/reject.csv) holds photos of an empty Tray, several Items, a
hand or an unknown thing. The model has no class for them. The only way the Station can
refuse one is the confidence threshold: an answer below it becomes `no_label`. This command
reports how often that happens.

    python -m smartbin.reject --checkpoint models/best.pt --root data/tray --sheet data/tray/reject.csv \\
        --training-manifest data/split.csv --split real_validation --sweep --out runs/tray-reject-validation

Read it next to the sweep of smartbin.evaluate on the same bucket: a higher threshold refuses
more of these photos and also more real Items. Choose on real_validation, then run real_test
once with the chosen --threshold.
"""
import argparse
import json
import statistics
from pathlib import Path

from . import LABELS
from .data import REJECT_FIELDS, REJECT_KINDS, read_csv, safe_path, sha256, write_csv, write_json
from .metrics import SWEEP_THRESHOLDS

SPLITS = ("real_validation", "real_test")


def rejection(kinds, predicted, confidence, threshold):
    """What the Station would do at this threshold: refuse below it, sort the rest by Label."""
    def part(indices):
        rejected = sum(confidence[i] < threshold for i in indices)
        return dict(samples=len(indices), rejected=rejected, rejection_rate=rejected / len(indices))

    everything = range(len(kinds))
    report = dict(threshold=threshold, **part(everything))
    # A photo that is not rejected lands in a Compartment: these are the mistakes.
    report["sorted_as"] = {
        label: sum(confidence[i] >= threshold and predicted[i] == index for i in everything)
        for index, label in enumerate(LABELS)
    }
    report["by_kind"] = {
        kind: part([i for i in everything if kinds[i] == kind]) for kind in REJECT_KINDS if kind in kinds
    }
    return report


def load_sheet(sheet, split):
    """Rows of the reject sheet in this bucket, after checking the sheet as a whole."""
    rows = read_csv(sheet)
    if not rows or tuple(rows[0]) != REJECT_FIELDS:
        raise ValueError(f"{sheet} needs the columns {', '.join(REJECT_FIELDS)} and at least one row")
    paths, buckets = set(), {}
    for row in rows:
        if row["kind"] not in REJECT_KINDS:
            raise ValueError(f"{row['path']}: kind must be one of {', '.join(REJECT_KINDS)}")
        if row["bucket"] not in ("dev", *SPLITS) or not row["session_id"]:
            raise ValueError(f"{row['path']}: needs a session and a bucket (dev, real_validation or real_test)")
        if row["path"] in paths:
            raise ValueError(f"{row['path']}: listed twice")
        paths.add(row["path"])
        if buckets.setdefault(row["session_id"], row["bucket"]) != row["bucket"]:
            raise ValueError(f"Session {row['session_id']} is in two buckets: a session stays in one")
    return [row for row in rows if row["bucket"] == split]


def check_against_training(training_rows, rows, split):
    """The checkpoint must not have seen these photos, nor anything else from their sessions."""
    hashes = {row["sha256"] for row in training_rows}
    sessions = {row.get("session_id"): row["split"] for row in training_rows if row.get("source") == "tray"}
    for row in rows:
        if row["sha256"] in hashes:
            raise ValueError(f"Reject photo is also in the training manifest: {row['path']}")
        if sessions.get(row["session_id"], split) != split:
            raise ValueError(f"Session {row['session_id']} is {sessions[row['session_id']]!r} in the training "
                             f"manifest, not {split!r}: {row['path']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--checkpoint", type=Path, required=True)
    parser.add_argument("--sheet", type=Path, required=True, help="reject.csv, as written by smartbin.collect --reject")
    parser.add_argument("--training-manifest", type=Path, required=True,
                        help="The frozen manifest recorded by training, to prove these photos are new to the model")
    parser.add_argument("--root", type=Path, default=Path("data/tray"))
    parser.add_argument("--split", choices=SPLITS, required=True, help="the bucket of the reject photos to use")
    parser.add_argument("--threshold", type=float, help="report rejections at this confidence threshold")
    parser.add_argument("--sweep", action="store_true", help="show every threshold side by side, on real_validation only")
    parser.add_argument("--device", choices=("cpu", "cuda"), default="cpu")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    if args.threshold is not None and not 0 <= args.threshold <= 1:
        parser.error("--threshold must be between 0 and 1")
    if args.sweep and args.split != "real_validation":
        parser.error("Use --sweep on real_validation only")

    from .models import WasteDataset, load_checkpoint
    from .train import device_for, loader, predict_batches

    device = device_for(args.device)
    model, meta = load_checkpoint(args.checkpoint, device)
    training_digest = meta["manifest_sha256"]
    if sha256(args.training_manifest) != training_digest:
        parser.error("Pass the frozen manifest recorded by training via --training-manifest")
    try:
        rows = load_sheet(args.sheet, args.split)
        if not rows:
            parser.error(f"No reject photos in bucket {args.split!r}")
        for row in rows:
            row["sha256"] = sha256(safe_path(args.root, row["path"]))
        check_against_training(read_csv(args.training_manifest), rows, args.split)
    except (ValueError, OSError) as error:
        parser.error(str(error))

    cfg = meta["config"] | {"workers": 0}
    import torch
    torch.set_num_threads(cfg["cpu_threads"])
    # The dataset wants a Label per row; these photos have none, and the placeholder is never read back.
    dataset = WasteDataset([row | {"label": LABELS[0]} for row in rows], args.root, cfg["size"])
    _, predicted, scores = predict_batches(model, loader(dataset, cfg, device), device)
    kinds = [row["kind"] for row in rows]

    report = {
        "split": args.split,
        "samples": len(rows),
        "kinds": {kind: kinds.count(kind) for kind in REJECT_KINDS if kind in kinds},
        "confidence": dict(min=min(scores), median=statistics.median(scores), max=max(scores)),
        "predicted": {label: predicted.count(index) for index, label in enumerate(LABELS)},
        "sheet_sha256": sha256(args.sheet),
        "training_manifest_sha256": training_digest,
        "checkpoint_sha256": sha256(args.checkpoint),
    }
    if args.threshold is not None:
        report["rejection"] = rejection(kinds, predicted, scores, args.threshold)
    if args.sweep:
        report["threshold_sweep"] = [rejection(kinds, predicted, scores, value) for value in SWEEP_THRESHOLDS]

    args.out.mkdir(parents=True, exist_ok=False)
    write_json(args.out / "metrics.json", report)
    details = [dict(path=row["path"], session_id=row["session_id"], kind=row["kind"], predicted=LABELS[guess],
                    confidence=confidence, sha256=row["sha256"])
               for row, guess, confidence in zip(rows, predicted, scores)]
    write_csv(args.out / "predictions.csv", details, tuple(details[0]))
    summary = {key: report[key] for key in ("split", "samples", "kinds", "confidence")}
    if args.threshold is not None:
        summary["rejection_rate"] = report["rejection"]["rejection_rate"]
    if args.sweep:
        summary["rejection_rate_by_threshold"] = {
            str(step["threshold"]): step["rejection_rate"] for step in report["threshold_sweep"]}
    print(json.dumps(summary, indent=2))


if __name__ == "__main__":
    main()
