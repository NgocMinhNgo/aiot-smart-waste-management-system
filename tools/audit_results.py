"""Cross-check the published SmartBin AI numbers against the files committed in the repo.

Recomputes, from split.csv, predictions.csv, history.jsonl and the JSON reports, every
figure quoted in smartbin-ai/README.md, data/README.md and docs/edge/README.md, and checks
the model digests. It does not run the model: the images are not in Git.

Standard library only. From the repo root:  py -3.12 tools/audit_results.py
"""
import csv
import hashlib
import json
import sys
from collections import Counter, defaultdict
from pathlib import Path

AI = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[1] / "smartbin-ai"
LABELS = ("organic", "recyclable", "non_recyclable")
problems = []


def check(name, ok, detail=""):
    print(("PASS " if ok else "FAIL ") + name + (f"  [{detail}]" if detail else ""))
    if not ok:
        problems.append(name)


def read(path):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        return list(csv.DictReader(stream))


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def f1_report(pairs):
    """pairs: iterable of (expected, predicted) label names."""
    pairs = list(pairs)
    f1s, recalls = {}, {}
    for label in LABELS:
        tp = sum(e == label and p == label for e, p in pairs)
        fp = sum(e != label and p == label for e, p in pairs)
        fn = sum(e == label and p != label for e, p in pairs)
        precision = tp / (tp + fp) if tp + fp else 0.0
        recall = tp / (tp + fn) if tp + fn else 0.0
        f1s[label] = 2 * precision * recall / (precision + recall) if precision + recall else 0.0
        recalls[label] = recall
    accuracy = sum(e == p for e, p in pairs) / len(pairs)
    return accuracy, sum(f1s.values()) / len(LABELS), recalls


print("== 1. Frozen manifest split.csv")
split_path = AI / "data/split.csv"
split_sha = digest(split_path)
rows = read(split_path)
summary = json.loads((AI / "data/summary.json").read_text(encoding="utf-8"))
manifest = json.loads((AI / "models/manifest.json").read_text(encoding="utf-8"))
run = json.loads((AI / "docs/baselines/baseline-v2-evalfix/run.json").read_text(encoding="utf-8"))
metrics = json.loads((AI / "docs/baselines/baseline-v2-evalfix/metrics.json").read_text(encoding="utf-8"))
check("split.csv sha256 matches summary.json", split_sha == summary["manifest_sha256"], split_sha[:12])
check("split.csv sha256 matches models/manifest.json", split_sha == manifest["manifest_sha256"])
check("split.csv sha256 matches run.json (training)", split_sha == run["manifest_sha256"])
check("split.csv sha256 matches metrics.json (evaluation)", split_sha == metrics["manifest_sha256"])
check("total rows == 24396 (summary.json, data/README)", len(rows) == summary["total"] == 24396, str(len(rows)))
by_split = Counter(r["split"] for r in rows)
check("train/validation/test == 17106/3639/3651",
      (by_split["train"], by_split["validation"], by_split["test"]) == (17106, 3639, 3651), str(dict(by_split)))
check("only train/validation/test splits present", set(by_split) == {"train", "validation", "test"})
check("all labels valid", {r["label"] for r in rows} == set(LABELS))
check("paths unique (case-insensitive)", len({r["path"].casefold() for r in rows}) == len(rows))
check("sha256 unique (no exact duplicate image listed twice)", len({r["sha256"] for r in rows}) == len(rows),
      f"{len(rows) - len({r['sha256'] for r in rows})} repeated")
group_splits, sha_splits = defaultdict(set), defaultdict(set)
for r in rows:
    group_splits[r["group"]].add(r["split"])
    sha_splits[r["sha256"]].add(r["split"])
check("no group crosses split boundaries", all(len(v) == 1 for v in group_splits.values()),
      f"{len(group_splits)} groups")
check("no sha256 crosses split boundaries", all(len(v) == 1 for v in sha_splits.values()))
asset_splits = defaultdict(set)
for r in rows:
    if r.get("original_asset"):
        asset_splits[(r["source"], r["original_asset"])].add(r["split"])
crossing = {k: v for k, v in asset_splits.items() if len(v) > 1}
check("no (source, original_asset) crosses split boundaries", not crossing,
      f"{len(crossing)} of {len(asset_splits)} assets cross" + (f", e.g. {sorted(crossing)[:3]}" if crossing else ""))
counted = Counter((r["source"], r["split"], r["label"]) for r in rows)
declared = {(c["source"], c["split"], c["label"]): c["count"] for c in summary["counts"]}
check("summary.json counts == recount of split.csv", dict(counted) == declared)
readme_labels = {"organic": (8236, 1764, 1759), "recyclable": (6120, 1312, 1310), "non_recyclable": (2750, 563, 582)}
label_split = Counter((r["label"], r["split"]) for r in rows)
check("data/README per-label table == recount",
      all(tuple(label_split[(k, s)] for s in ("train", "validation", "test")) == v for k, v in readme_labels.items()))
readme_sources = {
    "Food Waste Dataset": (66, 18, 12), "Fruits-360": (110, 20, 20),
    "Indian Urban and Rural Waste Detection Dataset": (599, 124, 126), "PackWISE": (1677, 337, 355),
    "RealWaste": (2741, 587, 587), "TACO": (108, 23, 23), "TrashNet": (1750, 375, 374),
    "Waste Classification Data v2": (10055, 2155, 2154)}
source_split = Counter((r["source"], r["split"]) for r in rows)
check("data/README per-source table == recount",
      all(tuple(source_split[(k, s)] for s in ("train", "validation", "test")) == v for k, v in readme_sources.items())
      and {r["source"] for r in rows} == set(readme_sources))
n = [label_split[("non_recyclable", s)] for s in ("train", "validation", "test")]
shares = [round(100 * v / sum(n), 1) for v in n]
check("non_recyclable share 70.6/14.5/14.9 %", shares == [70.6, 14.5, 14.9], str(shares))
quality = Counter(r["label_quality"] for r in rows)
print("     label_quality tiers:", dict(quality))
print("     class balance (train):", {k: label_split[(k, "train")] for k in LABELS})

print("== 2. Baseline test results (predictions.csv vs metrics.json vs README claims)")
preds = read(AI / "docs/baselines/baseline-v2-evalfix/predictions.csv")
by_path = {r["path"]: r for r in rows}
test_paths = {r["path"] for r in rows if r["split"] == "test"}
check("predictions cover exactly the 3651 test rows", {p["path"] for p in preds} == test_paths and len(preds) == 3651)
check("expected labels in predictions == labels in split.csv",
      all(by_path[p["path"]]["label"] == p["expected"] for p in preds))
pairs = [(p["expected"], p["predicted"]) for p in preds]
accuracy, macro, recalls = f1_report(pairs)
correct = sum(e == p for e, p in pairs)
check("correct == 3558 / 3651", correct == 3558, f"{correct}/{len(pairs)}")
check("accuracy recomputed == metrics.json (97.45 %)", abs(accuracy - metrics["accuracy"]) < 1e-12 and round(100 * accuracy, 2) == 97.45,
      f"{accuracy:.6f}")
check("macro-F1 recomputed == metrics.json (97.29 %)", abs(macro - metrics["macro_f1"]) < 1e-9 and round(100 * macro, 2) == 97.29,
      f"{macro:.6f}")
matrix = [[sum(e == a and p == b for e, p in pairs) for b in LABELS] for a in LABELS]
check("confusion matrix recomputed == metrics.json", matrix == metrics["confusion_matrix_rows_true_cols_pred"], str(matrix))
check("9 of 582 non_recyclable test images routed to recyclable", matrix[2][1] == 9 and sum(matrix[2]) == 582)
wrong = [p for p in preds if p["expected"] != p["predicted"]]
confident_wrong = sum(float(p["confidence"]) >= 0.95 for p in wrong)
check("93 errors, 28 of them with confidence >= 0.95", len(wrong) == 93 and confident_wrong == 28,
      f"{len(wrong)} wrong, {confident_wrong} confident")
check("metrics.json checkpoint_sha256 == models/best.pt", metrics["checkpoint_sha256"] == digest(AI / "models/best.pt"))
print("     selective routing on TEST (illustration only, thresholds must be chosen on validation):")
for threshold in (0.0, 0.8, 0.9, 0.95, 0.99):
    kept = [p for p in preds if float(p["confidence"]) >= threshold]
    bad = sum(p["expected"] != p["predicted"] for p in kept)
    print(f"       thr>={threshold:<4}: accept {len(kept):4d} ({100 * len(kept) / len(preds):5.1f}%), "
          f"errors among accepted {bad:3d} ({100 * bad / len(kept):.2f}%)")
by_source = defaultdict(list)
for p in preds:
    by_source[p["source"]].append(p["expected"] == p["predicted"])
print("     test accuracy by source:")
for source, values in sorted(by_source.items()):
    stored = metrics["by_source"][source]["accuracy"]
    flag = "" if abs(stored - sum(values) / len(values)) < 1e-12 else "  <-- differs from metrics.json"
    print(f"       {source:48s} {sum(values):4d}/{len(values):4d} = {100 * sum(values) / len(values):6.2f}%{flag}")

print("== 3. Training history")
history = [json.loads(line) for line in (AI / "docs/baselines/baseline-v2-evalfix/history.jsonl").read_text(encoding="utf-8").splitlines()]
best = max(history, key=lambda h: h["macro_f1"])
check("best validation macro-F1 is epoch 9", best["epoch"] == 9 == manifest["epoch"], f"{best['macro_f1']:.4f}")
check("run stopped at epoch 14 (9 + patience 5)", history[-1]["epoch"] == 14 and run["config"]["patience"] == 5)
check("epochs 1-3 head, then finetune", [h["phase"] for h in history[:4]] == ["head"] * 3 + ["finetune"])
check("validation sample count in history == 3639", all(h["samples"] == 3639 for h in history))
check("run.json config == configs/baseline.json",
      run["config"] == json.loads((AI / "configs/baseline.json").read_text(encoding="utf-8")))

print("== 4. Model bundle digests")
for name, expected in manifest["files_sha256"].items():
    check(f"sha256 {name}", digest(AI / "models" / name) == expected)
for size in ("224", "160"):
    ptq = json.loads((AI / f"docs/edge/ptq-{size}.json").read_text(encoding="utf-8"))
    check(f"ptq-{size}.json model_sha256 == manifest .espdl digest",
          ptq["model_sha256"] == manifest["files_sha256"][f"mobilenet-v2-{size}.espdl"])
    check(f"ptq-{size}.json model_bytes == file size",
          ptq["model_bytes"] == (AI / "models" / f"mobilenet-v2-{size}.espdl").stat().st_size)
    check(f"ptq-{size}.json onnx_sha256 == manifest pre_simplification_sha256",
          ptq["onnx_sha256"] == manifest["variants"][size]["pre_simplification_sha256"])

print("== 5. INT8 simulation (comparison-*.json, sources-*.csv vs handoff README)")
claims = {
    "224": dict(acc=(97.61, 90.19), f1=(97.32, 88.38), recall_n=(95.38, 73.18), lost=298, recovered=28, n_to_r=(18, 119), packwise=66),
    "160": dict(acc=(96.48, 87.50), f1=(96.17, 84.66), recall_n=(96.27, 66.61)),
}
for size, claim in claims.items():
    report = json.loads((AI / f"docs/edge/comparison-{size}.json").read_text(encoding="utf-8"))
    fp, q = report["fp32"], report["ppq_simulated"]
    check(f"{size}: accuracy FP32->INT8 {claim['acc']}",
          (round(100 * fp["accuracy"], 2), round(100 * q["accuracy"], 2)) == claim["acc"])
    check(f"{size}: macro-F1 FP32->INT8 {claim['f1']}",
          (round(100 * fp["macro_f1"], 2), round(100 * q["macro_f1"], 2)) == claim["f1"])
    check(f"{size}: non_recyclable recall FP32->INT8 {claim['recall_n']}",
          (round(100 * fp["classes"]["non_recyclable"]["recall"], 2),
           round(100 * q["classes"]["non_recyclable"]["recall"], 2)) == claim["recall_n"])
    check(f"{size}: evaluated on 3639 validation rows, not a subset",
          fp["samples"] == q["samples"] == 3639 and not report["stratified_subset"] and report["split"] == "validation")
    for key in ("fp32", "ppq_simulated"):
        m = report[key]["confusion_matrix_rows_true_cols_pred"]
        check(f"{size}: {key} confusion matrix consistent with accuracy and supports",
              abs(sum(m[i][i] for i in range(3)) / 3639 - report[key]["accuracy"]) < 1e-12
              and [sum(r) for r in m] == [1764, 1312, 563])
    check(f"{size}: macro_f1_drop_pp consistent", abs(report["macro_f1_drop_pp"] - 100 * (fp["macro_f1"] - q["macro_f1"])) < 1e-9)
    sources = read(AI / f"docs/edge/sources-{size}.csv")
    totals = {k: sum(int(s[k]) for s in sources) for k in ("total", "fp_correct", "int_correct", "lost", "recovered", "int_N_to_R")}
    fm, qm = fp["confusion_matrix_rows_true_cols_pred"], q["confusion_matrix_rows_true_cols_pred"]
    check(f"{size}: sources csv totals == comparison json",
          totals["total"] == 3639 and totals["fp_correct"] == sum(fm[i][i] for i in range(3))
          and totals["int_correct"] == sum(qm[i][i] for i in range(3)) and totals["int_N_to_R"] == qm[2][1], str(totals))
    check(f"{size}: per-source fp_correct - lost + recovered == int_correct",
          all(int(s["fp_correct"]) - int(s["lost"]) + int(s["recovered"]) == int(s["int_correct"]) for s in sources))
    check(f"{size}: per-source totals == validation rows per source in split.csv",
          all(int(s["total"]) == source_split[(s["source"], "validation")] for s in sources))
    check(f"{size}: 'changed' == lost + recovered + (wrong->different wrong)", report["changed"] >= totals["lost"] + totals["recovered"],
          f"changed={report['changed']} lost={totals['lost']} recovered={totals['recovered']}")
    if "lost" in claim:
        check(f"{size}: lost {claim['lost']}, recovered {claim['recovered']}",
              (totals["lost"], totals["recovered"]) == (claim["lost"], claim["recovered"]))
        check(f"{size}: non_recyclable->recyclable {claim['n_to_r']}", (fm[2][1], qm[2][1]) == claim["n_to_r"])
        packwise = next(s for s in sources if s["source"] == "PackWISE")
        check(f"{size}: PackWISE is {claim['packwise']} of those", int(packwise["int_N_to_R"]) == claim["packwise"])
fp224 = json.loads((AI / "docs/edge/comparison-224.json").read_text(encoding="utf-8"))["fp32"]
check("FP32 ONNX 224 validation accuracy == PyTorch epoch-9 validation accuracy",
      abs(fp224["accuracy"] - best["accuracy"]) < 1e-12, f"onnx {fp224['accuracy']:.6f} vs torch {best['accuracy']:.6f}")
print(f"     note: macro-F1 onnx {fp224['macro_f1']:.6f} vs torch-GPU {best['macro_f1']:.6f} "
      f"(same accuracy, a few predictions flip between CPU ONNX and CUDA)")

print("== 6. Derived subsets (V3, tray V5, calibration V3)")
by_sha = {r["sha256"]: r for r in rows}
excluded = read(AI / "data/excluded-v3.csv")
actions = Counter(r["audit_action"] for r in excluded)
check("excluded-v3: 226 unique rows, all present in split.csv",
      len(excluded) == 226 == len({r["sha256"] for r in excluded}) and all(r["sha256"] in by_sha for r in excluded))
check("excluded-v3: 58 proposed drops + 168 to review", sorted(actions.values()) == [58, 168], str(dict(actions)))
print("     excluded-v3 reasons:", dict(Counter(r["audit_reason"] for r in excluded)))
print("     excluded-v3 by split:", dict(Counter(by_sha[r["sha256"]]["split"] for r in excluded)))
dropped = {r["sha256"] for r in excluded}
v3 = Counter(r["split"] for r in rows if r["sha256"] not in dropped)
check("V3 == 16981/3614/3575", (v3["train"], v3["validation"], v3["test"]) == (16981, 3614, 3575))
tray = [by_sha[r["sha256"]] for r in read(AI / "data/tray-v5.csv")]
tray_split = Counter(r["split"] for r in tray)
check("tray-v5 == 690 rows, 486/109/95", len(tray) == 690 and (tray_split["train"], tray_split["validation"], tray_split["test"]) == (486, 109, 95))
check("tray-v5 has no quarantined image", not any(r["sha256"] in dropped for r in tray))
print("     tray-v5 sources:", dict(Counter(r["source"] for r in tray)))
print("     tray-v5 labels :", dict(Counter(r["label"] for r in tray)))
calibration = [by_sha[r["sha256"]] for r in read(AI / "data/calibration-v3.csv")]
check("calibration-v3 == 192 train rows, 64 per label",
      len(calibration) == 192 and {r["split"] for r in calibration} == {"train"}
      and Counter(r["label"] for r in calibration) == {label: 64 for label in LABELS})
cal_sources = Counter(r["source"] for r in calibration)
check("calibration-v3 has 10 PackWISE images", cal_sources["PackWISE"] == 10, str(dict(cal_sources)))

print()
print(f"RESULT: {len(problems)} failed check(s)")
for name in problems:
    print("  -", name)
