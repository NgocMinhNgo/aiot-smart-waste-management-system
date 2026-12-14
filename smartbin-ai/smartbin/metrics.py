"""Classification and selective prediction metrics."""
from collections import defaultdict

import numpy as np
from sklearn.metrics import accuracy_score, confusion_matrix, precision_recall_fscore_support

from . import LABELS

# Confidence thresholds shown side by side when one has to be chosen on validation data.
SWEEP_THRESHOLDS = (0, 0.5, 0.6, 0.7, 0.8, 0.85, 0.9, 0.95, 0.99)


def summarize(expected, predicted, confidence, threshold=None):
    ids = range(len(LABELS))
    precision, recall, f1, support = precision_recall_fscore_support(
        expected, predicted, labels=list(ids), zero_division=0)
    result = {
        "samples": len(expected),
        "accuracy": float(accuracy_score(expected, predicted)),
        "macro_f1": float(f1.mean()),
        "classes": {
            label: dict(precision=float(precision[i]), recall=float(recall[i]),
                        f1=float(f1[i]), support=int(support[i]))
            for i, label in enumerate(LABELS)
        },
        "labels": LABELS,
        "confusion_matrix_rows_true_cols_pred": confusion_matrix(
            expected, predicted, labels=list(ids)).tolist(),
    }
    if threshold is not None:
        accepted = np.asarray(confidence) >= threshold
        correct = np.asarray(expected) == np.asarray(predicted)
        count = int(accepted.sum())
        result["routing"] = dict(threshold=threshold, accepted=count,
            coverage=float(accepted.mean()), errors=int((accepted & ~correct).sum()),
            correct_among_accepted=float(correct[accepted].mean()) if count else None)
    return result


def breakdown(rows, expected, predicted, confidence, threshold=None):
    report = summarize(expected, predicted, confidence, threshold)
    sources = defaultdict(list)
    items = defaultdict(list)
    for i, row in enumerate(rows):
        sources[row["source"]].append(i)
        item_type = row.get("item_type")
        if item_type:
            items[item_type].append(i)
    report["by_source"] = {
        source: summarize(
            [expected[i] for i in indices], [predicted[i] for i in indices],
            [confidence[i] for i in indices], threshold)
        for source, indices in sorted(sources.items())
    }
    report["by_item_type"] = {
        name: {
            "samples": len(indices),
            "accuracy": sum(expected[i] == predicted[i] for i in indices) / len(indices),
        }
        for name, indices in sorted(items.items())
    }
    return report
