"""Export static ONNX and optional training-only calibration inputs."""
import argparse
import json
import random
import shutil
import statistics
import time
from pathlib import Path

import numpy as np
import torch
from PIL import Image

from . import LABELS
from .data import load_split, safe_path, sha256, write_json
from .models import MEAN, PAD, STD, load_checkpoint, preprocess


def calibration_rows(rows, size, seed):
    rng = random.Random(seed)
    by_label = {}
    for label in LABELS:
        candidates = sorted(
            (row for row in rows if row["split"] == "train" and row["label"] == label),
            key=lambda row: row["path"])
        rng.shuffle(candidates)
        candidates.sort(key=lambda row: row["source"] != "tray")
        group_seen = set()
        priority, remainder = [], []
        for row in candidates:
            key = row["group"]
            (remainder if key in group_seen else priority).append(row)
            group_seen.add(key)
        by_label[label] = priority + remainder
    result = []
    for i in range(max(map(len, by_label.values()), default=0)):
        for label in LABELS:
            if i < len(by_label[label]):
                result.append(by_label[label][i])
                if len(result) == size:
                    return result
    return result


def sample(row, root, size):
    with Image.open(safe_path(root, row["path"])) as image:
        return preprocess(image, size).numpy()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--checkpoint", type=Path, required=True)
    parser.add_argument("--manifest", type=Path)
    parser.add_argument("--root", type=Path, default=Path("data/raw"))
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--calibration-count", type=int, default=0)
    parser.add_argument("--size", type=int, choices=(160, 224))
    parser.add_argument("--calibration-v3", action="store_true",
                        help="Use the reviewed training subset with the frozen V2 checkpoint")
    args = parser.parse_args()
    if args.calibration_v3 and (not args.manifest or args.calibration_count):
        parser.error("Use --manifest data/split.csv and omit --calibration-count with --calibration-v3")
    if args.calibration_count < 0 or (args.calibration_count and not args.manifest):
        parser.error("Calibration needs a manifest and nonnegative sample count")
    import onnx
    import onnxruntime as ort

    args.out.mkdir(parents=True, exist_ok=False)
    model, meta = load_checkpoint(args.checkpoint)
    config = meta["config"]
    size = args.size or config["size"]
    torch.set_num_threads(config["cpu_threads"])
    rows = []
    if args.manifest:
        if sha256(args.manifest) != meta["manifest_sha256"]:
            parser.error("Use the frozen training manifest")
        rows = load_split(args.manifest, args.root)
    tensor = torch.zeros(1, 3, size, size)
    path = args.out / "model.onnx"
    torch.onnx.export(model, tensor, path, input_names=["pixels"], output_names=["logits"],
                      opset_version=18, dynamo=False)
    graph = onnx.load(path)
    onnx.checker.check_model(graph)
    session = ort.InferenceSession(str(path), providers=["CPUExecutionProvider"])
    rng = random.Random(42)
    groups = [[r for r in rows if r["split"] == "validation" and r["label"] == label]
              for label in LABELS]
    for group in groups:
        rng.shuffle(group)
    parity_rows = [g[i] for i in range(10) for g in groups if i < len(g)]
    example = [sample(row, args.root, size) for row in parity_rows]
    if not example:
        example = [tensor.numpy()[0], np.random.default_rng(42).normal(size=tensor.shape[1:]).astype("float32")]
    timings = []
    max_error = 0.0
    for pixels in example:
        pixels = pixels[None, ...]
        with torch.inference_mode():
            expected = model(torch.from_numpy(pixels)).numpy()
        actual = session.run(["logits"], {"pixels": pixels})[0]
        np.testing.assert_allclose(actual, expected, rtol=1e-3, atol=1e-4)
        if actual.argmax() != expected.argmax():
            raise ValueError("ONNX top-1 differs from PyTorch")
        max_error = max(max_error, float(np.max(np.abs(actual - expected))))
    for _ in range(30):
        start = time.perf_counter()
        session.run(["logits"], {"pixels": example[0][None, ...]})
        timings.append(1000 * (time.perf_counter() - start))
    if parity_rows:
        golden = args.out / "golden"
        golden.mkdir()
        for i, row in enumerate(parity_rows[:3]):
            original = safe_path(args.root, row["path"])
            shutil.copyfile(original, golden / f"{i:02}{original.suffix}")
            pixels = example[i][None, ...]
            np.save(golden / f"{i:02}-input.npy", pixels)
            np.save(golden / f"{i:02}-logits.npy", session.run(["logits"], {"pixels": pixels})[0])
    cal = calibration_rows(rows, args.calibration_count, config["seed"]) if args.calibration_count else []
    if args.calibration_v3:
        from .manifests import build
        cal = build(args.manifest.parent)["calibration-v3"]
    if cal:
        np.save(args.out / "calibration.npy", np.stack([sample(row, args.root, size) for row in cal]))
        write_json(args.out / "calibration.json", [
            {key: row[key] for key in ("path", "sha256", "group", "source", "label", "split")}
            for row in cal])
    result = {
        "labels": LABELS, "preprocess_version": meta["preprocess_version"],
        "input_shape_nchw": list(tensor.shape), "input_color": "RGB", "dtype": "float32",
        "mean": MEAN, "std": STD, "scale": 255, "pad": PAD,
        "architecture": config["architecture"], "checkpoint_sha256": sha256(args.checkpoint),
        "manifest_sha256": meta["manifest_sha256"], "opset": 18,
        "operators": sorted({node.op_type for node in graph.graph.node}),
        "onnx_sha256": sha256(path), "onnx_bytes": path.stat().st_size,
        "parity_max_abs_logit_diff": max_error, "parity_samples": len(example),
        "calibration_samples": len(cal),
        "cpu_onnx_forward_only_ms": {
            "p50": statistics.median(timings), "p95": float(np.percentile(timings, 95))},
    }
    if cal:
        result["calibration_sha256"] = sha256(args.out / "calibration.npy")
    write_json(args.out / "metadata.json", result)
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
