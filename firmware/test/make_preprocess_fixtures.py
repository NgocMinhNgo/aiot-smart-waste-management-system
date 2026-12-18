"""Write the reference data for firmware/test/native/test_preprocess.cpp.

The expected values come from the training code itself (smartbin.models.prepare and
tensor_from_canvas), so the C++ port in firmware/lib/smartbin_core is checked against
what the model was trained on, not against a second description of it.

Run with the AI environment, from the repo root:

    smartbin-ai\\.venvs\\smartbin-api\\Scripts\\python.exe firmware/test/make_preprocess_fixtures.py

Rerun it only when the preprocessing or the Pillow version changes, and commit the result.
"""
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "smartbin-ai"))
from smartbin.models import PREPROCESS_VERSION, prepare, tensor_from_canvas  # noqa: E402

OUT = Path(__file__).resolve().parent / "native" / "fixtures" / "preprocess.bin"
INPUT_EXPONENT = -6  # espdl_input_exponent in smartbin-ai/models/manifest.json

# (width, height, canvas size). Small images keep the file small; the ratios are the real ones.
CASES = [
    (160, 120, 112),  # the QVGA -> 224 ratio (0.7), landscape
    (120, 160, 112),  # same, portrait
    (64, 48, 32),     # the QVGA -> 160 ratio (0.5)
    (100, 75, 32),    # strong shrink: wide filter
    (75, 100, 32),
    (33, 50, 24),     # odd sizes: rounding of the short side
    (50, 33, 24),
    (20, 15, 32),     # enlarging
    (15, 20, 32),
    (40, 40, 40),     # nothing to resize
    (48, 48, 24),     # square shrink
    (1000, 1, 8),     # the short side must not collapse to zero
    (7, 3, 5),
]


def picture(width, height, seed):
    """Noise on top of a gradient: every filter tap matters, and no value repeats by luck."""
    rng = np.random.RandomState(seed)
    noise = rng.randint(0, 256, size=(height, width, 3))
    ramp = np.linspace(0, 255, width)[None, :, None] * np.ones((height, 1, 3))
    pixels = np.where(rng.rand(height, width, 1) < 0.7, noise, ramp).astype(np.uint8)
    return Image.fromarray(pixels, "RGB")


def quantize(tensor):
    """ESP-DL on the ESP32-S3: divide by 2^exponent, round half up, clamp to int8."""
    scaled = tensor.numpy().astype(np.float32) * np.float32(2.0 ** -INPUT_EXPONENT)
    return np.clip(np.floor(scaled + np.float32(0.5)), -128, 127).astype(np.int8)


def main():
    chunks = [b"SBPF1\n", struct.pack("<H", len(CASES))]
    for seed, (width, height, size) in enumerate(CASES):
        image = picture(width, height, seed)
        canvas = prepare(image, size)
        chunks += [struct.pack("<HHH", width, height, size), image.tobytes(), canvas.tobytes()]

    # Quantisation table: a strip holding every pixel value once, through the real normalisation.
    strip = Image.fromarray(np.repeat(np.arange(256, dtype=np.uint8)[None, :, None], 3, axis=2), "RGB")
    table = quantize(tensor_from_canvas(strip))  # [channel][0][pixel]
    chunks += [struct.pack("<b", INPUT_EXPONENT), table[:, 0, :].tobytes()]

    # One full image through letterbox + quantisation, in the NHWC order ESP-DL uses.
    width, height, size = CASES[0]
    nhwc = quantize(tensor_from_canvas(prepare(picture(width, height, 0), size))).transpose(1, 2, 0)
    chunks.append(np.ascontiguousarray(nhwc).tobytes())

    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_bytes(b"".join(chunks))
    import PIL
    print(f"{OUT.relative_to(ROOT)}: {OUT.stat().st_size} bytes, {len(CASES)} cases, "
          f"{PREPROCESS_VERSION}, Pillow {PIL.__version__}, numpy {np.__version__}")


if __name__ == "__main__":
    main()
