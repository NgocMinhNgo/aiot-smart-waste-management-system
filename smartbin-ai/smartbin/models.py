"""Models and shared RGB preprocessing."""
import random

import numpy as np
import torch
from PIL import Image, ImageEnhance, ImageOps
from torch import nn
from torch.utils.data import Dataset

from . import LABELS
from .data import safe_path

MEAN = (0.485, 0.456, 0.406)
STD = (0.229, 0.224, 0.225)
PAD = (114, 114, 114)
PREPROCESS_VERSION = "rgb-letterbox-bilinear-v1"


def prepare(image, size):
    image = ImageOps.exif_transpose(image).convert("RGB")
    width, height = image.size
    # Integer rounding shared with the firmware specification.
    long_side = max(width, height)
    scaled = tuple(max(1, (side * size + long_side // 2) // long_side)
                   for side in (width, height))
    image = image.resize(scaled, Image.Resampling.BILINEAR)
    canvas = Image.new("RGB", (size, size), PAD)
    canvas.paste(image, ((size - scaled[0]) // 2, (size - scaled[1]) // 2))
    return canvas


def tensor_from_canvas(canvas):
    pixels = np.asarray(canvas, dtype=np.float32) / np.float32(255)
    pixels = (pixels - np.asarray(MEAN, dtype=np.float32)) / np.asarray(STD, dtype=np.float32)
    return torch.from_numpy(pixels.transpose(2, 0, 1).copy())


def augment_image(image):
    image = ImageOps.exif_transpose(image).convert("RGB")
    if random.random() < 0.5:
        image = ImageOps.mirror(image)
    image = ImageEnhance.Brightness(image).enhance(random.uniform(0.8, 1.2))
    image = ImageEnhance.Color(image).enhance(random.uniform(0.85, 1.15))
    return image.rotate(random.uniform(-10, 10), Image.Resampling.BILINEAR, fillcolor=PAD)


def preprocess(image, size):
    return tensor_from_canvas(prepare(image, size))


class WasteDataset(Dataset):
    def __init__(self, rows, root, size, augment=False, teacher_size=None):
        self.rows = rows
        self.paths = [safe_path(root, row["path"]) for row in rows]
        self.size = size
        self.augment = augment
        self.teacher_size = teacher_size

    def __len__(self):
        return len(self.rows)

    def __getitem__(self, index):
        with Image.open(self.paths[index]) as image:
            pixels = augment_image(image) if self.augment else ImageOps.exif_transpose(image)
            student = preprocess(pixels, self.size)
            teacher = preprocess(pixels, self.teacher_size) if self.teacher_size else None
        label = LABELS.index(self.rows[index]["label"])
        if teacher is not None:
            return student, label, teacher
        return student, label


def conv(in_channels, out_channels, kernel, stride=1, groups=1):
    return nn.Sequential(
        nn.Conv2d(in_channels, out_channels, kernel, stride, kernel // 2,
                  groups=groups, bias=False),
        nn.BatchNorm2d(out_channels),
        nn.ReLU(inplace=True),
    )


class TinyDS(nn.Module):
    def __init__(self):
        super().__init__()
        self.features = nn.Sequential(
            conv(3, 16, 3, 2),
            conv(16, 16, 3, 2, 16), conv(16, 24, 1),
            conv(24, 24, 3, 2, 24), conv(24, 32, 1),
            conv(32, 32, 3, 2, 32), conv(32, 48, 1),
            conv(48, 48, 3, 1, 48), conv(48, 64, 1),
        )
        self.classifier = nn.Linear(64, len(LABELS))

    def forward(self, pixels):
        features = self.features(pixels)
        pooled = nn.functional.adaptive_avg_pool2d(features, 1).flatten(1)
        return self.classifier(pooled)


def make_model(config, initialize=False):
    name = config["architecture"]
    pretrained = config["pretrained"] and initialize
    width = config["width"]
    if name == "tiny_ds_cnn":
        if width != 1 or config["pretrained"]:
            raise ValueError("tiny_ds_cnn requires width=1 and pretrained=false")
        return TinyDS()

    from torchvision import models as vision

    if name == "mobilenet_v2":
        if config["pretrained"] and width != 1:
            raise ValueError("Torchvision MobileNetV2 pretrained requires width=1")
        weights = vision.MobileNet_V2_Weights.IMAGENET1K_V2 if pretrained else None
        model = vision.mobilenet_v2(weights=weights, width_mult=width)
    elif name == "mobilenet_v3_small":
        if config["pretrained"] and width != 1:
            raise ValueError("Torchvision MobileNetV3 Small pretrained requires width=1")
        weights = vision.MobileNet_V3_Small_Weights.IMAGENET1K_V1 if pretrained else None
        model = vision.mobilenet_v3_small(weights=weights, width_mult=width)
    else:
        raise ValueError(f"Unknown architecture: {name}")
    original = model.classifier[-1]
    model.classifier[-1] = nn.Linear(original.in_features, len(LABELS))
    return model


def load_checkpoint(path, device="cpu"):
    checkpoint = torch.load(path, map_location=device, weights_only=True)
    if (tuple(checkpoint["labels"]) != LABELS
            or checkpoint["preprocess_version"] != PREPROCESS_VERSION):
        raise ValueError("Checkpoint label order or preprocessing does not match")
    model = make_model(checkpoint["config"]).to(device)
    model.load_state_dict(checkpoint["weights"])
    return model.eval(), checkpoint
