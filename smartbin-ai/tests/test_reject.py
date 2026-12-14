"""smartbin.reject: the arithmetic and the checks on the sheet.

The command itself, with a real checkpoint, runs in test_pipeline.
"""
import tempfile
import unittest
from pathlib import Path

from smartbin.metrics import SWEEP_THRESHOLDS
from smartbin.reject import check_against_training, load_sheet, rejection

HEADER = "path,session_id,bucket,kind,note\n"


class RejectionTest(unittest.TestCase):
    def test_counts_what_falls_below_the_threshold(self):
        kinds = ["empty", "empty", "hand", "multiple"]
        predicted = [0, 1, 1, 2]
        confidence = [0.40, 0.95, 0.80, 0.60]
        report = rejection(kinds, predicted, confidence, 0.8)
        self.assertEqual((report["threshold"], report["samples"], report["rejected"], report["rejection_rate"]),
                         (0.8, 4, 2, 0.5))
        # The two that got through went into the recyclable Compartment.
        self.assertEqual(report["sorted_as"], {"organic": 0, "recyclable": 2, "non_recyclable": 0})
        self.assertEqual(report["by_kind"], {
            "empty": dict(samples=2, rejected=1, rejection_rate=0.5),
            "multiple": dict(samples=1, rejected=1, rejection_rate=1.0),
            "hand": dict(samples=1, rejected=0, rejection_rate=0.0),
        })
        self.assertEqual(report["rejected"] + sum(report["sorted_as"].values()), report["samples"])

    def test_the_threshold_itself_is_accepted_as_on_the_station(self):
        # firmware/lib/smartbin_core/src/sb_sort.cpp refuses only when confidence < minimum.
        self.assertEqual(rejection(["empty"], [0], [0.8], 0.8)["rejected"], 0)
        self.assertEqual(rejection(["empty"], [0], [0.7999], 0.8)["rejected"], 1)

    def test_a_higher_threshold_never_rejects_fewer(self):
        kinds = ["empty", "hand", "unknown", "multiple", "empty"]
        confidence = [0.34, 0.55, 0.72, 0.9, 0.999]
        counts = [rejection(kinds, [0] * 5, confidence, value)["rejected"] for value in SWEEP_THRESHOLDS]
        self.assertEqual(counts, sorted(counts))
        self.assertEqual((counts[0], counts[-1]), (0, 4))


class SheetTest(unittest.TestCase):
    def sheet(self, body, header=HEADER):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        path = Path(folder.name) / "reject.csv"
        path.write_text(header + body, encoding="utf-8")
        return path

    def test_only_the_asked_bucket_is_used(self):
        path = self.sheet("reject/v/empty/01.jpg,v,real_validation,empty,\n"
                          "reject/t/hand/01.jpg,t,real_test,hand,\n"
                          "reject/d/unknown/01.jpg,d,dev,unknown,a key ring\n")
        self.assertEqual([row["path"] for row in load_sheet(path, "real_validation")], ["reject/v/empty/01.jpg"])
        self.assertEqual([row["kind"] for row in load_sheet(path, "real_test")], ["hand"])

    def test_a_sheet_that_cannot_be_trusted_is_refused(self):
        cases = (
            ("columns", "reject/v/empty/01.jpg,v,empty,\n", "path,session_id,kind,note\n"),
            ("columns", "", HEADER),
            ("kind must be", "reject/v/smoke/01.jpg,v,real_validation,smoke,\n", HEADER),
            ("session and a bucket", "reject/v/empty/01.jpg,,real_validation,empty,\n", HEADER),
            ("session and a bucket", "reject/v/empty/01.jpg,v,test,empty,\n", HEADER),
            ("listed twice", "reject/v/empty/01.jpg,v,real_validation,empty,\n" * 2, HEADER),
            ("two buckets", "reject/v/empty/01.jpg,v,real_validation,empty,\nreject/v/hand/01.jpg,v,real_test,hand,\n", HEADER),
        )
        for message, body, header in cases:
            with self.subTest(body=body), self.assertRaisesRegex(ValueError, message):
                load_sheet(self.sheet(body, header), "real_validation")

    def test_the_model_must_not_know_the_photos_or_their_session(self):
        training = [
            dict(path="a.jpg", source="TrashNet", session_id="", sha256="aa", split="train"),
            dict(path="tray/1.jpg", source="tray", session_id="day01", sha256="bb", split="train"),
            dict(path="tray/2.jpg", source="tray", session_id="val01", sha256="cc", split="real_validation"),
        ]
        photo = dict(path="reject/val01/empty/01.jpg", session_id="val01", sha256="dd")
        check_against_training(training, [photo], "real_validation")  # same session, same bucket: fine
        check_against_training(training, [photo | {"session_id": "val02"}], "real_validation")  # a new session: fine
        with self.assertRaisesRegex(ValueError, "also in the training manifest"):
            check_against_training(training, [photo | {"sha256": "aa"}], "real_validation")
        with self.assertRaisesRegex(ValueError, "Session day01 is 'train'"):
            check_against_training(training, [photo | {"session_id": "day01"}], "real_validation")
        with self.assertRaisesRegex(ValueError, "Session val01 is 'real_validation'"):
            check_against_training(training, [photo], "real_test")


if __name__ == "__main__":
    unittest.main()
