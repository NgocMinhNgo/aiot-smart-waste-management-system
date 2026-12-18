"""FastAPI interface for the Express integration."""
import io
import math
import os
import re
from pathlib import Path
from threading import BoundedSemaphore
from typing import Literal

from fastapi import FastAPI, HTTPException, Request
from fastapi.concurrency import run_in_threadpool
from PIL import Image, ImageOps, UnidentifiedImageError
from pydantic import BaseModel

from . import LABELS
from .data import sha256

MAX_BYTES = 2 * 1024 * 1024
MAX_PIXELS = 2_000_000
EVENT_ID = re.compile(r"[A-Za-z0-9][A-Za-z0-9_.:-]{0,127}")


class Prediction(BaseModel):
    label: Literal["organic", "recyclable", "non_recyclable"]
    confidence: float
    eventId: str
    modelVersion: str


def jpeg_from_bytes(payload):
    try:
        with Image.open(io.BytesIO(payload), formats=["JPEG"]) as source:
            if source.width * source.height > MAX_PIXELS:
                raise HTTPException(413, "JPEG dimensions exceed limit")
            return ImageOps.exif_transpose(source).convert("RGB")
    except Image.DecompressionBombError as error:
        raise HTTPException(413, "JPEG dimensions exceed limit") from error
    except (UnidentifiedImageError, OSError, SyntaxError, ValueError) as error:
        raise HTTPException(422, "Invalid JPEG") from error


def create_app(predictor, model_version):
    app = FastAPI(title="SmartBin AI", version="1.0")
    slot = BoundedSemaphore(1)

    @app.get("/health")
    def health():
        return {"status": "ready", "modelVersion": model_version}

    @app.post("/predict", response_model=Prediction)
    async def predict(request: Request, eventId: str):
        if not EVENT_ID.fullmatch(eventId):
            raise HTTPException(422, "Invalid eventId")
        if request.headers.get("content-type", "").split(";", 1)[0].strip().lower() != "image/jpeg":
            raise HTTPException(415, "Expected raw image/jpeg")
        declared = request.headers.get("content-length", "")
        if declared.isdigit() and int(declared) > MAX_BYTES:
            raise HTTPException(413, "JPEG exceeds limit")
        # Read the upload before taking the inference slot. Otherwise one stalled
        # client (for example a camera board that loses Wi-Fi mid-upload) holds the
        # only slot and every other request gets 429 until its connection dies.
        payload = bytearray()
        async for chunk in request.stream():
            if len(payload) + len(chunk) > MAX_BYTES:
                raise HTTPException(413, "JPEG exceeds limit")
            payload.extend(chunk)
        if not slot.acquire(blocking=False):
            raise HTTPException(429, "Inference busy")
        try:
            def infer():
                return predictor(jpeg_from_bytes(payload))

            label, confidence = await run_in_threadpool(infer)
            if label not in LABELS or not math.isfinite(confidence) or not 0 <= confidence <= 1:
                raise HTTPException(503, "Invalid model output")
            return Prediction(label=label, confidence=confidence, eventId=eventId,
                              modelVersion=model_version)
        finally:
            slot.release()

    return app


def app_from_env():
    import torch

    from .models import load_checkpoint, preprocess

    bundled = Path(__file__).resolve().parents[1] / "models" / "best.pt"
    path = Path(os.environ.get("SMARTBIN_CHECKPOINT") or bundled)
    if path.resolve() == bundled.resolve():
        import json
        manifest = json.loads(bundled.with_name("manifest.json").read_text(encoding="utf-8"))
        if sha256(path) != manifest["files_sha256"]["best.pt"]:
            raise ValueError("Bundled checkpoint checksum mismatch")
    torch.set_num_threads(int(os.getenv("SMARTBIN_CPU_THREADS", "4")))
    model, meta = load_checkpoint(path)
    size = meta["config"]["size"]

    @torch.inference_mode()
    def predictor(image):
        values = model(preprocess(image, size).unsqueeze(0)).softmax(1)
        confidence, label = values.max(1)
        return LABELS[label.item()], confidence.item()

    version = f"{meta['model_version']}@{sha256(path)[:12]}"
    return create_app(predictor, version)
