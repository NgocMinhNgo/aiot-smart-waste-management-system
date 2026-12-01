"""Generate tiny, synthetic images for pipeline smoke tests only."""
import argparse
import random
from pathlib import Path

from PIL import Image

from . import LABELS
from .data import FIELDS, write_csv, write_json


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=False)
    folder = args.out / "raw/tray"
    folder.mkdir(parents=True)
    rng = random.Random(413)
    rows = []
    for session in range(14):
        bucket = {12: "real_validation", 13: "real_test"}.get(session, "dev")
        for label_id, label in enumerate(LABELS):
            image = Image.new("RGB", (36, 28))
            pixels = []
            for _ in range(36 * 28):
                channels = [rng.randint(0, 95) for _ in LABELS]
                channels[label_id] += 128
                pixels.append(tuple(channels))
            image.putdata(pixels)
            name = f"{session:02}-{label_id}.jpg"
            image.save(folder / name, quality=85)
            rows.append(dict(path=f"tray/{name}", source="tray", source_label="synthetic",
                item_type=f"synthetic_{label}", object_id=name, session_id=f"session-{session:02}",
                bucket=bucket, decision="include", label=label, reason="synthetic smoke fixture"))
    write_csv(args.out / "review.csv", rows, FIELDS)
    write_json(args.out / "config.json", dict(architecture="tiny_ds_cnn", size=64, pretrained=False,
        head_epochs=0, finetune_epochs=1, batch_size=8, cpu_threads=2))


if __name__ == "__main__":
    main()
