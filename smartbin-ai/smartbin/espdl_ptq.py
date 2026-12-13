"""Experimental ESP32-S3 INT8 export from the SmartBin ONNX bundle."""
import argparse
import shutil
import importlib.metadata
import json
from pathlib import Path

import numpy as np
import torch
from torch.utils.data import DataLoader, TensorDataset

from .data import sha256, write_json


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bundle", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--root", type=Path, default=Path("data/images"))
    parser.add_argument("--manifest", type=Path, default=Path("data/split.csv"))
    parser.add_argument("--count", type=int, default=0, help="0 export only, 300 balanced validation, -1 full validation")
    args = parser.parse_args()
    if args.count not in (-1, 0, 300, 3639):
        parser.error("Use -1, 0, 300 or 3639")
    torch.set_num_threads(4)
    from esp_ppq.api import espdl_quantize_onnx

    bundle = args.bundle
    meta = json.loads((bundle / "metadata.json").read_text(encoding="utf-8"))
    sample_rows = json.loads((bundle / "calibration.json").read_text(encoding="utf-8"))
    shape = tuple(meta["input_shape_nchw"])
    model = bundle / "model.onnx"
    if sha256(model) != meta["onnx_sha256"]:
        parser.error("ONNX digest differs from export metadata")
    if sha256(bundle / "calibration.npy") != meta["calibration_sha256"] or sha256(args.manifest) != meta["manifest_sha256"]:
        parser.error("Calibration or manifest digest mismatch")
    calibration = np.load(bundle / "calibration.npy", allow_pickle=False)
    if (calibration.dtype != np.float32 or calibration.ndim != 4 or calibration.shape[1:] != shape[1:]
            or len(calibration) < 8 or len(calibration) != len(sample_rows)
            or len(calibration) != meta["calibration_samples"]
            or any(row["split"] != "train" for row in sample_rows)
            or not np.isfinite(calibration).all()):
        parser.error("Need at least eight matching float32 training inputs; use diverse real samples")
    loader = DataLoader(TensorDataset(torch.from_numpy(calibration)), batch_size=1, shuffle=False)
    args.out.mkdir(parents=True, exist_ok=False)
    output = args.out / "model.espdl"
    # PPQ simplifies ONNX in place. Keep the original for parity checks.
    working = shutil.copyfile(model, args.out / "working.onnx")
    graph = espdl_quantize_onnx(
        onnx_import_file=str(working), espdl_export_file=str(output),
        calib_dataloader=loader, calib_steps=len(loader),
        input_shape=list(shape), target="esp32s3", quant_type="w8a8",
        collate_fn=lambda batch: batch[0], device="cpu",
        error_report=True, export_test_values=True, verbose=1,
    )
    write_json(args.out / "ptq.json", {
        "target": "esp32s3", "format": "w8a8",
        "esp_ppq": importlib.metadata.version("esp-ppq"),
        "model_bytes": output.stat().st_size, "model_sha256": sha256(output),
        "onnx_sha256": meta["onnx_sha256"], "calibration_samples": len(calibration),
        "calibration_sha256": sha256(bundle / "calibration.npy"),
    })


    if not args.count:
        return
    from esp_ppq.executor import TorchExecutor
    from .compare import compare
    executor = TorchExecutor(graph=graph, device="cpu")
    def predict(x):
        return executor.forward(inputs=x)[0].detach().cpu().numpy()
    compare(model, args.root, args.out, shape[-1], predict, args.count, args.manifest)


if __name__ == "__main__":
    main()
