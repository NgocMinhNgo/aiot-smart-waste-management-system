"""Measure laptop /predict latency from a client."""
import argparse
import itertools
import time
from pathlib import Path

import httpx
import numpy as np

from . import LABELS
from .data import write_json


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--url", default="http://127.0.0.1:8000/predict")
    parser.add_argument("--images", type=Path, nargs="+", required=True)
    parser.add_argument("--count", type=int, default=100)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    if args.count < 1 or args.out.exists():
        parser.error("Use a positive count and a fresh output path")
    inputs = itertools.cycle([path.read_bytes() for path in args.images])
    milliseconds, failures = [], []
    version = None
    with httpx.Client(timeout=5.0) as client:
        for i in range(args.count + 1):
            event_id = f"benchmark-{i:05}"
            start = time.perf_counter()
            try:
                response = client.post(args.url, params={"eventId": event_id},
                    headers={"Content-Type": "image/jpeg"}, content=next(inputs))
                elapsed = (time.perf_counter() - start) * 1000
                response.raise_for_status()
                result = response.json()
                if (result["eventId"] != event_id or result["label"] not in LABELS or
                        not 0 <= result["confidence"] <= 1):
                    raise ValueError("Invalid prediction contract")
                if version is not None and result["modelVersion"] != version:
                    raise ValueError("Model version changed during benchmark")
                version = result["modelVersion"]
                if i == 0:
                    first_ms = elapsed
                else:
                    milliseconds.append(elapsed)
            except (httpx.HTTPError, ValueError, KeyError, TypeError) as error:
                failures.append({"eventId": event_id, "error": str(error)})
                if i == 0:
                    first_ms = None
    stats = {}
    if milliseconds:
        stats = {f"p{percentile}": float(np.percentile(milliseconds, percentile))
                 for percentile in (50, 95, 99)}
    args.out.parent.mkdir(parents=True, exist_ok=True)
    write_json(args.out, {"scope": "HTTP JPEG request to FastAPI, includes preprocessing",
              "modelVersion": version, "first_request_ms": first_ms,
              "measured_calls": args.count, "successes_after_first": len(milliseconds),
              "latency_ms": stats, "failures": failures})
    if failures:
        raise SystemExit(f"{len(failures)} failed requests. See {args.out}")
    print(stats)


if __name__ == "__main__":
    main()
