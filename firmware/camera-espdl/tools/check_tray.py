"""Verify the tray deployment against the export report and the linked S3 app."""
import hashlib
import json
from pathlib import Path
import sys


def main():
    camera = Path(__file__).resolve().parents[1]
    bundle = camera.parents[1] / "smartbin-ai" / "models" / "tray-12.1.5-roi"
    report = json.loads((bundle / "score.json").read_text(encoding="utf-8"))
    model = (bundle / "model.espdl").read_bytes()
    digest = hashlib.sha256(model).hexdigest()
    if digest != report["model_sha"] or len(model) != report["bytes"]:
        raise SystemExit("Unexpected tray model, check score.json")
    path = Path(sys.argv[1]) if len(sys.argv) > 1 else camera / ".pio/build/s3-tray/firmware.bin"
    app = path.read_bytes()
    if app.count(model) != 1 or b"tray-12.1.5-roi" not in app or b"SBMAN RESULT" not in app:
        raise SystemExit("Expected one V12.1.5 model and USB manual classification in the app")
    print("V12.1.5 ROI OK", digest)


if __name__ == "__main__":
    main()
