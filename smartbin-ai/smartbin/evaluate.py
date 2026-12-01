"""Evaluate a frozen checkpoint on a declared split."""
import argparse
import json
from pathlib import Path

from . import LABELS
from .data import load_split, read_csv, sha256, write_csv, write_json
from .metrics import breakdown
from .models import WasteDataset, load_checkpoint
from .train import device_for, loader, predict_batches


def check_external_rows(training_rows, external_rows):
    hashes = {row["sha256"] for row in training_rows}
    ids = {
        field: {(row["source"], row[field]) for row in training_rows if row.get(field)}
        for field in ("object_id", "session_id")
    }
    for row in external_rows:
        if row["sha256"] in hashes:
            raise ValueError(f"External image shares sha256 with the training manifest: {row['path']}")
        for field, keys in ids.items():
            if (row["source"], row.get(field)) in keys:
                raise ValueError(f"External image shares {field} with the training manifest: {row['path']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--checkpoint", type=Path, required=True)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--training-manifest", type=Path,
                        help="Recorded training manifest, required for a separate holdout manifest")
    parser.add_argument("--root", type=Path, default=Path("data/raw"))
    parser.add_argument("--split", choices=("validation", "test", "real_validation", "real_test", "source_holdout"),
                        required=True)
    parser.add_argument("--label-quality", choices=("pilot_policy", "weak_source"),
                        help="Evaluate only a documented label tier")
    parser.add_argument("--threshold", type=float)
    parser.add_argument("--sweep", action="store_true", help="Show confidence tradeoffs on validation only")
    parser.add_argument("--device", choices=("cpu", "cuda"), default="cpu")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    if args.threshold is not None and not 0 <= args.threshold <= 1:
        parser.error("--threshold must be between 0 and 1")
    if args.sweep and args.split not in {"validation", "real_validation"}:
        parser.error("Use --sweep on validation only")
    device = device_for(args.device)
    model, meta = load_checkpoint(args.checkpoint, device)
    manifest_digest = sha256(args.manifest)
    training_digest = meta["manifest_sha256"]
    external = manifest_digest != training_digest
    if external:
        if args.split not in {"real_validation", "real_test", "source_holdout"}:
            parser.error("A separate manifest must use an external holdout split")
        if args.training_manifest is None or sha256(args.training_manifest) != training_digest:
            parser.error("Pass the frozen manifest recorded by training via --training-manifest")
    rows = [row for row in load_split(args.manifest, args.root) if row["split"] == args.split]
    if external:
        try:
            check_external_rows(read_csv(args.training_manifest), rows)
        except ValueError as error:
            parser.error(str(error))
    if args.label_quality:
        rows = [row for row in rows if row.get("label_quality") == args.label_quality]
    if not rows:
        parser.error(f"No rows for split {args.split!r} and label tier {args.label_quality!r}")
    cfg = meta["config"] | {"workers": 0}
    import torch
    torch.set_num_threads(cfg["cpu_threads"])
    dataset = WasteDataset(rows, args.root, cfg["size"])
    expected, predicted, scores = predict_batches(model, loader(dataset, cfg, device), device)
    report = breakdown(rows, expected, predicted, scores, args.threshold)
    report.update(split=args.split, label_quality=args.label_quality, manifest_sha256=manifest_digest,
                  training_manifest_sha256=training_digest,
                  checkpoint_sha256=sha256(args.checkpoint))
    # One deterministic representative per object, plus frame-level results above.
    objects = {}
    for i, row in enumerate(rows):
        if row["object_id"]:
            objects.setdefault((row["source"], row["object_id"]), i)
    if objects:
        indices = list(objects.values())
        report["one_frame_per_object"] = breakdown(
            [rows[i] for i in indices], [expected[i] for i in indices],
            [predicted[i] for i in indices], [scores[i] for i in indices], args.threshold)
    if args.sweep:
        from .metrics import summarize
        report["threshold_sweep"] = [
            summarize(expected, predicted, scores, value)["routing"]
            for value in (0, 0.5, 0.6, 0.7, 0.8, 0.85, 0.9, 0.95, 0.99)
        ]
    args.out.mkdir(parents=True, exist_ok=False)
    write_json(args.out / "metrics.json", report)
    details = [dict(path=row["path"], source=row["source"], item_type=row.get("item_type", ""),
                    group=row["group"], expected=LABELS[truth], predicted=LABELS[guess],
                    confidence=confidence)
               for row, truth, guess, confidence in zip(rows, expected, predicted, scores)]
    write_csv(args.out / "predictions.csv", details, tuple(details[0]))
    print(json.dumps({key: report[key] for key in ("split", "samples", "accuracy", "macro_f1")}, indent=2))


if __name__ == "__main__":
    main()
