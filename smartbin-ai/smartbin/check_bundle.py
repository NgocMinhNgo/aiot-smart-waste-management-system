"""Check model digests, exercise the CPU API and optionally compare ONNX outputs."""
import argparse
import hashlib
import io
import json
import os
from pathlib import Path
from unittest.mock import patch


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--onnx", action="store_true")
    args = parser.parse_args()
    base = Path(__file__).resolve().parents[1] / "models"
    meta = json.loads((base / "manifest.json").read_text(encoding="utf-8"))
    for name, expected in meta["files_sha256"].items():
        if hashlib.sha256((base / name).read_bytes()).hexdigest() != expected:
            raise ValueError(f"Model checksum failed: {name}")
        print("SHA256 OK", name)

    from fastapi.testclient import TestClient
    from PIL import Image
    from .service import app_from_env

    jpeg = io.BytesIO()
    Image.new("RGB", (320, 240), (138, 85, 21)).save(jpeg, "JPEG")
    with patch.dict(os.environ, SMARTBIN_CHECKPOINT=""):
        app = app_from_env()
    with TestClient(app) as client:
        health = client.get("/health")
        health.raise_for_status()
        result = client.post("/predict", params={"eventId": "smoke-1"},
                             content=jpeg.getvalue(), headers={"Content-Type": "image/jpeg"})
        result.raise_for_status()
        obj = result.json()
        if not (obj["eventId"] == "smoke-1" and obj["label"] in meta["labels"]
                and obj["modelVersion"] == health.json()["modelVersion"]
                and 0 <= obj["confidence"] <= 1):
            raise ValueError(obj)
        print("API OK (synthetic input)", obj)

    if args.onnx:
        import numpy as np
        import onnxruntime as ort
        import torch
        from .models import load_checkpoint, preprocess
        net, _ = load_checkpoint(base / "best.pt")
        for size in (160, 224):
            sess = ort.InferenceSession(str(base / f"mobilenet-v2-{size}.onnx"),
                                        providers=["CPUExecutionProvider"])
            x = preprocess(Image.open(jpeg), size)[None]
            with torch.inference_mode():
                y = net(x).numpy()
            z = sess.run(None, {"pixels": x.numpy()})[0]
            np.testing.assert_allclose(z, y, atol=1e-4, rtol=1e-3)
            print("ONNX OK", size)


if __name__ == "__main__":
    main()
