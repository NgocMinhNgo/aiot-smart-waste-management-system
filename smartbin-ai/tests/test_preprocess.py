import unittest

import numpy as np
from PIL import Image

from smartbin.models import MEAN, PAD, STD, prepare, preprocess, tensor_from_canvas

RED = (200, 30, 30)


def content_box(canvas):
    """Bounding box (left, top, right, bottom) of pixels that are not padding."""
    pixels = np.asarray(canvas)
    mask = (pixels != np.asarray(PAD, dtype=np.uint8)).any(axis=2)
    rows, cols = np.where(mask.any(axis=1))[0], np.where(mask.any(axis=0))[0]
    return int(cols[0]), int(rows[0]), int(cols[-1]) + 1, int(rows[-1]) + 1


class LetterboxTest(unittest.TestCase):
    def test_geometry_follows_the_integer_rounding_shared_with_firmware(self):
        cases = {
            # (width, height, size): (left, top, right, bottom)
            (320, 240, 224): (0, 28, 224, 196),
            (240, 320, 224): (28, 0, 196, 224),
            (1600, 1200, 160): (0, 20, 160, 140),
            (333, 500, 224): (37, 0, 186, 224),   # 333*224/500 = 149.18 -> 149, offset (224-149)//2
            (500, 333, 224): (0, 37, 224, 186),
            (640, 427, 160): (0, 26, 160, 133),   # 427*160/640 = 106.75 -> 107, offset (160-107)//2
            (96, 96, 96): (0, 0, 96, 96),
        }
        for (width, height, size), expected in cases.items():
            with self.subTest(width=width, height=height, size=size):
                canvas = prepare(Image.new("RGB", (width, height), RED), size)
                self.assertEqual(canvas.size, (size, size))
                self.assertEqual(canvas.mode, "RGB")
                self.assertEqual(content_box(canvas), expected)

    def test_short_side_never_collapses_to_zero(self):
        canvas = prepare(Image.new("RGB", (1000, 1), RED), 224)
        self.assertEqual(content_box(canvas), (0, 111, 224, 112))

    def test_padding_and_content_values(self):
        canvas = prepare(Image.new("RGB", (320, 240), RED), 224)
        self.assertEqual(canvas.getpixel((0, 0)), PAD)
        self.assertEqual(canvas.getpixel((223, 223)), PAD)
        self.assertEqual(canvas.getpixel((112, 112)), RED)

    def test_other_modes_are_converted_to_rgb(self):
        for mode in ("L", "RGBA", "P", "CMYK"):
            with self.subTest(mode=mode):
                self.assertEqual(prepare(Image.new(mode, (40, 30)), 64).mode, "RGB")


class NormalizationTest(unittest.TestCase):
    def test_tensor_layout_and_values(self):
        tensor = preprocess(Image.new("RGB", (320, 240), RED), 224)
        self.assertEqual(tuple(tensor.shape), (3, 224, 224))
        self.assertEqual(str(tensor.dtype), "torch.float32")
        for channel in range(3):
            with self.subTest(channel=channel):
                self.assertAlmostEqual(tensor[channel, 0, 0].item(),
                                       (PAD[channel] / 255 - MEAN[channel]) / STD[channel], places=5)
                self.assertAlmostEqual(tensor[channel, 112, 112].item(),
                                       (RED[channel] / 255 - MEAN[channel]) / STD[channel], places=5)

    def test_tensor_does_not_alias_the_canvas(self):
        canvas = Image.new("RGB", (8, 8), RED)
        tensor = tensor_from_canvas(canvas)
        before = tensor.clone()
        canvas.paste((0, 0, 0), (0, 0, 8, 8))
        self.assertTrue((tensor == before).all())


if __name__ == "__main__":
    unittest.main()
