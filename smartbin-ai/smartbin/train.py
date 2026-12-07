"""Train a three-class SmartBin model."""
import argparse
import importlib.metadata
import json
import os
import platform
import random
import time
from collections import Counter
from pathlib import Path

import numpy as np
import torch
from torch import nn
from torch.utils.data import DataLoader

from . import LABELS
from .data import load_split, sha256, write_json
from .metrics import summarize
from .models import PREPROCESS_VERSION, WasteDataset, load_checkpoint, make_model

DEFAULT_CONFIG = {
    "architecture": "mobilenet_v2", "width": 1.0, "size": 224, "pretrained": True,
    "head_epochs": 3, "finetune_epochs": 15, "patience": 5, "batch_size": 16,
    "head_lr": 0.001, "backbone_lr": 0.0001, "weight_decay": 0.0001,
    "class_weighted": False, "seed": 42, "workers": 0, "cpu_threads": 4,
}


def device_for(name):
    if name == "cuda" and not torch.cuda.is_available():
        raise ValueError("CUDA requested but unavailable. Check NVIDIA driver and CUDA torch wheel.")
    return torch.device(name)


def seed_all(seed, cpu_threads):
    os.environ.setdefault("CUBLAS_WORKSPACE_CONFIG", ":4096:8")
    random.seed(seed)
    np.random.seed(seed)
    torch.manual_seed(seed)
    torch.set_num_threads(cpu_threads)
    torch.backends.cudnn.benchmark = False
    torch.use_deterministic_algorithms(True)


def seed_worker(_worker_id):
    seed = torch.initial_seed() % (2 ** 32)
    random.seed(seed)
    np.random.seed(seed)


def loader(dataset, cfg, device, training=False):
    generator = torch.Generator().manual_seed(cfg["seed"])
    return DataLoader(dataset, batch_size=cfg["batch_size"], shuffle=training,
        num_workers=cfg["workers"], pin_memory=device.type == "cuda",
        generator=generator, worker_init_fn=seed_worker)


@torch.inference_mode()
def predict_batches(model, batches, device):
    model.eval()
    expected, predicted, confidence = [], [], []
    for images, labels in batches:
        probabilities = model(images.to(device)).softmax(dim=1)
        scores, ids = probabilities.max(dim=1)
        expected.extend(labels.tolist())
        predicted.extend(ids.cpu().tolist())
        confidence.extend(scores.cpu().tolist())
    return expected, predicted, confidence


def train_epoch(model, batches, optimizer, loss_fn, device, freeze, teacher, alpha, temp):
    model.train()
    if freeze:
        model.features.eval()
    total, count = 0.0, 0
    for batch in batches:
        images, labels = (value.to(device, non_blocking=True) for value in batch[:2])
        optimizer.zero_grad(set_to_none=True)
        logits = model(images)
        loss = loss_fn(logits, labels)
        if teacher is not None:
            with torch.no_grad():
                targets = (teacher(batch[2].to(device)) / temp).softmax(dim=1)
            soft_loss = nn.functional.kl_div((logits / temp).log_softmax(dim=1),
                                             targets, reduction="batchmean")
            loss = (1 - alpha) * loss + alpha * temp ** 2 * soft_loss
        loss.backward()
        optimizer.step()
        count += len(labels)
        total += loss.item() * len(labels)
    return total / count


def save_checkpoint(path, value):
    temporary = path.with_suffix(".tmp")
    torch.save(value, temporary)
    temporary.replace(path)


def run(args):
    config = json.loads(args.config.read_text(encoding="utf-8-sig"))
    if config.keys() - DEFAULT_CONFIG.keys():
        raise ValueError(f"Unknown config fields: {sorted(config.keys() - DEFAULT_CONFIG.keys())}")
    cfg = DEFAULT_CONFIG | config
    if (min(cfg[name] for name in ("size", "batch_size", "patience", "cpu_threads")) < 1
            or cfg["size"] < 32 or cfg["width"] <= 0 or cfg["finetune_epochs"] < 1
            or cfg["head_epochs"] < 0 or cfg["workers"] < 0
            or min(cfg["head_lr"], cfg["backbone_lr"]) <= 0):
        raise ValueError("Invalid training configuration")
    if not 0 <= args.alpha <= 1 or args.temperature <= 0:
        raise ValueError("KD needs alpha in [0,1] and temperature > 0")
    root = args.root.resolve()
    seed_all(cfg["seed"], cfg["cpu_threads"])
    device = device_for(args.device)
    rows = load_split(args.manifest, root)
    manifest_digest = sha256(args.manifest)
    train_rows = [row for row in rows if row["split"] == "train"]
    val_rows = [row for row in rows if row["split"] == "validation"]
    if any({row["label"] for row in part} != set(LABELS) for part in (train_rows, val_rows)):
        raise ValueError("Train and validation both require all classes")

    teacher, teacher_size = None, None
    if args.teacher:
        teacher, meta = load_checkpoint(args.teacher, device)
        if meta["manifest_sha256"] != manifest_digest:
            raise ValueError("Teacher requires the same reviewed split manifest")
        teacher_size = meta["config"]["size"]
    train_data = WasteDataset(train_rows, root, cfg["size"], augment=True,
                              teacher_size=teacher_size)
    val_data = WasteDataset(val_rows, root, cfg["size"])
    train_batches = loader(train_data, cfg, device, training=True)
    val_batches = loader(val_data, cfg, device)
    model = make_model(cfg, initialize=True).to(device)

    weights = None
    if cfg["class_weighted"]:
        counts = Counter(row["label"] for row in train_rows)
        weights = torch.tensor([len(train_rows) / (len(LABELS) * counts[key]) for key in LABELS],
                               dtype=torch.float32, device=device)
    loss_fn = nn.CrossEntropyLoss(weight=weights)
    args.out.mkdir(parents=True, exist_ok=False)
    packages = {}
    for name in ("torch", "torchvision", "Pillow", "numpy", "scikit-learn"):
        try:
            packages[name] = importlib.metadata.version(name)
        except importlib.metadata.PackageNotFoundError:
            packages[name] = None
    metadata = {
        "config": cfg, "labels": LABELS, "preprocess_version": PREPROCESS_VERSION,
        "manifest_sha256": manifest_digest, "python": platform.python_version(),
        "packages": packages, "device": str(device), "cuda": torch.version.cuda,
        "device_name": torch.cuda.get_device_name(device) if device.type == "cuda" else platform.processor(),
        "model_version": args.out.name, "parameters": sum(p.numel() for p in model.parameters()),
        "teacher_sha256": sha256(args.teacher) if args.teacher else None,
        "kd_alpha": args.alpha if args.teacher else None,
        "kd_temperature": args.temperature if args.teacher else None,
    }
    write_json(args.out / "run.json", metadata)
    best_f1, epoch = -1.0, 0
    for freeze, duration in ((True, cfg["head_epochs"]), (False, cfg["finetune_epochs"])):
        if duration == 0:
            continue
        model.features.requires_grad_(not freeze)
        head = list(model.classifier.parameters())
        head_ids = {id(parameter) for parameter in head}
        backbone = [parameter for parameter in model.parameters()
                    if parameter.requires_grad and id(parameter) not in head_ids]
        groups = [{"params": head, "lr": cfg["head_lr"]}]
        if backbone:
            groups.append({"params": backbone, "lr": cfg["backbone_lr"]})
        optimizer = torch.optim.AdamW(groups, weight_decay=cfg["weight_decay"])
        stale = 0
        for _ in range(duration):
            start = time.perf_counter()
            epoch += 1
            loss = train_epoch(model, train_batches, optimizer, loss_fn, device, freeze,
                               teacher, args.alpha, args.temperature)
            report = summarize(*predict_batches(model, val_batches, device))
            metrics = dict(epoch=epoch, phase="head" if freeze else "finetune",
                           train_loss=loss, seconds=time.perf_counter() - start, **report)
            with (args.out / "history.jsonl").open("a", encoding="utf-8") as stream:
                stream.write(json.dumps(metrics) + "\n")
            state = metadata | {"epoch": epoch, "validation": report, "weights": model.state_dict()}
            save_checkpoint(args.out / "last.pt", state)
            if report["macro_f1"] > best_f1:
                best_f1 = report["macro_f1"]
                save_checkpoint(args.out / "best.pt", state)
                stale = 0
            else:
                stale += 1
            print(f"epoch={epoch} phase={metrics['phase']} loss={loss:.4f} "
                  f"val_macro_f1={report['macro_f1']:.4f} seconds={metrics['seconds']:.2f}", flush=True)
            if not freeze and stale >= cfg["patience"]:
                break


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--config", type=Path, required=True)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--root", type=Path, default=Path("data/raw"))
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--device", choices=("cpu", "cuda"), default="cpu")
    parser.add_argument("--teacher", type=Path)
    parser.add_argument("--alpha", type=float, default=0.5)
    parser.add_argument("--temperature", type=float, default=3.0)
    run(parser.parse_args())


if __name__ == "__main__":
    main()
