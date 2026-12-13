import random
import numpy as np
import torch
import onnxruntime as ort
from . import LABELS
from .metrics import summarize
from .export import sample
from .data import read_csv, write_csv, write_json


def compare(model, root, out, size, predict, count, manifest):
    rows = [r for r in read_csv(manifest) if r["split"] == "validation"]
    if not rows or (count == 3639 and len(rows) != count):
        raise ValueError("Unexpected validation size")
    if count == 300:
        rng = random.Random(42)
        rows = [r for label in LABELS for r in rng.sample(
            [v for v in rows if v["label"] == label], 100)]
    opts = ort.SessionOptions()
    opts.intra_op_num_threads = 4
    session = ort.InferenceSession(str(model), opts, providers=["CPUExecutionProvider"])
    actual, fp, quant, details = [], [], [], []
    with torch.no_grad():
        for i, r in enumerate(rows):
            x = sample(r, root, size)[None]
            a = session.run(None, {"pixels":x})[0]
            b = predict(torch.from_numpy(x))
            for v in (a,b):
                if v.size != 3 or not np.isfinite(v).all():
                    raise ValueError("Bad model output")
            actual.append(LABELS.index(r["label"]))
            fp.append(int(a.argmax()))
            quant.append(int(b.argmax()))
            details.append(dict(path=r["path"], expected=r["label"], fp32=LABELS[fp[-1]],
                                ppq=LABELS[quant[-1]]))
            if i % 100 == 0:
                print("Validation", i+1, "/", len(rows), flush=True)
    report = dict(split="validation", size=size, stratified_subset=count==300,
                  fp32=summarize(actual, fp, []), ppq_simulated=summarize(actual, quant, []),
                  changed=sum(a!=b for a,b in zip(fp,quant)))
    report["macro_f1_drop_pp"] = 100*(report["fp32"]["macro_f1"]-report["ppq_simulated"]["macro_f1"])
    write_csv(out/"predictions.csv", details, list(details[0]))
    write_json(out/"comparison.json", report)
    print(report)
