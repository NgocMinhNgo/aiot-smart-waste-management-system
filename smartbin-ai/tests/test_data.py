import random
import tempfile
import unittest
from collections import Counter
from pathlib import Path

from smartbin import LABELS
from smartbin.data import SOURCES, near_pairs, safe_path, scan_archive
from smartbin.metrics import breakdown, summarize


class SafePathTest(unittest.TestCase):
    def test_only_relative_posix_paths_inside_the_root_are_accepted(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            self.assertEqual(safe_path(root, "tray/day01/a.jpg"), (root / "tray" / "day01" / "a.jpg").resolve())
            for bad in ("", "../a.jpg", "tray/../../a.jpg", "/etc/passwd", "tray\\a.jpg", "C:/a.jpg"):
                with self.subTest(path=bad), self.assertRaises(ValueError):
                    safe_path(root, bad)


class NearPairsTest(unittest.TestCase):
    def test_bucketing_finds_every_pair_within_four_bits(self):
        rng = random.Random(7)
        rows = []
        for index in range(120):
            base = rng.getrandbits(64)
            rows.append(dict(path=f"{index:03}-a", sha256=f"a{index}", dhash=base))
            flipped = base
            for bit in rng.sample(range(64), rng.randint(1, 7)):
                flipped ^= 1 << bit
            rows.append(dict(path=f"{index:03}-b", sha256=f"b{index}", dhash=flipped))
        expected = {
            (left["path"], right["path"])
            for i, right in enumerate(rows) for left in rows[:i]
            if (left["dhash"] ^ right["dhash"]).bit_count() <= 4
        }
        found = {(pair["path_a"], pair["path_b"]) for pair in near_pairs(rows)}
        self.assertTrue(expected, "fixture should contain near pairs")
        self.assertEqual(found, expected)

    def test_exact_copies_are_not_reported_as_near_pairs(self):
        rows = [dict(path="a", sha256="same", dhash=5), dict(path="b", sha256="same", dhash=5)]
        self.assertEqual(list(near_pairs(rows)), [])


class ArchiveTest(unittest.TestCase):
    @unittest.skipIf(SOURCES.is_file(), "data/sources.json is present on this machine")
    def test_missing_source_catalogue_is_reported_clearly(self):
        with tempfile.TemporaryDirectory() as folder:
            with self.assertRaisesRegex(ValueError, "sources.json"):
                scan_archive("trashnet", Path(folder) / "archive.zip", Path(folder) / "raw")


class CalibrationRowsTest(unittest.TestCase):
    def test_selection_is_balanced_train_only_and_spreads_over_groups(self):
        try:
            from smartbin.export import calibration_rows
        except ImportError as error:  # export needs torch only; keep the message useful
            self.skipTest(str(error))
        rows = []
        for label in LABELS:
            for group in range(6):
                for frame in range(3):
                    rows.append(dict(path=f"{label}/{group}/{frame}.jpg", label=label, split="train",
                                     group=f"{label}-{group}", source="tray" if group == 0 else "public"))
            rows.append(dict(path=f"{label}/val.jpg", label=label, split="validation",
                             group=f"{label}-val", source="tray"))
        chosen = calibration_rows(rows, 18, seed=42)
        self.assertEqual(len(chosen), 18)
        self.assertEqual({row["split"] for row in chosen}, {"train"})
        self.assertEqual(Counter(row["label"] for row in chosen), {label: 6 for label in LABELS})
        self.assertEqual(len({row["group"] for row in chosen}), 18, "one frame per group before repeats")
        self.assertEqual({row["source"] for row in chosen[:3]}, {"tray"}, "tray images come first")
        self.assertEqual(chosen, calibration_rows(rows, 18, seed=42), "same seed, same selection")


class MetricsTest(unittest.TestCase):
    def test_summary_and_routing(self):
        expected = [0, 0, 1, 1, 2, 2]
        predicted = [0, 1, 1, 1, 2, 0]
        confidence = [0.9, 0.6, 0.95, 0.7, 0.99, 0.85]
        report = summarize(expected, predicted, confidence, threshold=0.8)
        self.assertEqual(report["samples"], 6)
        self.assertAlmostEqual(report["accuracy"], 4 / 6)
        self.assertEqual(report["confusion_matrix_rows_true_cols_pred"], [[1, 1, 0], [0, 2, 0], [1, 0, 1]])
        self.assertAlmostEqual(report["classes"]["recyclable"]["precision"], 2 / 3)
        self.assertAlmostEqual(report["classes"]["non_recyclable"]["recall"], 0.5)
        self.assertAlmostEqual(report["macro_f1"], (0.5 + 0.8 + 2 / 3) / 3)
        self.assertEqual(report["routing"], dict(threshold=0.8, accepted=4, coverage=4 / 6, errors=1,
                                                 correct_among_accepted=0.75))

    def test_routing_with_nothing_accepted(self):
        routing = summarize([0, 1], [0, 1], [0.2, 0.3], threshold=0.9)["routing"]
        self.assertEqual((routing["accepted"], routing["errors"], routing["correct_among_accepted"]), (0, 0, None))

    def test_breakdown_groups_by_source_and_item_type(self):
        rows = [dict(source="tray", item_type="banana"), dict(source="tray", item_type=""),
                dict(source="public", item_type="banana")]
        report = breakdown(rows, [0, 1, 0], [0, 2, 1], [0.9, 0.9, 0.9])
        self.assertEqual(list(report["by_source"]), ["public", "tray"])
        self.assertEqual(report["by_source"]["tray"]["samples"], 2)
        self.assertEqual(report["by_item_type"], {"banana": {"samples": 2, "accuracy": 0.5}})


if __name__ == "__main__":
    unittest.main()
