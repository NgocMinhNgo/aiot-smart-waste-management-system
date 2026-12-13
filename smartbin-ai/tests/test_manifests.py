import unittest
from pathlib import Path
from collections import Counter

from smartbin.manifests import build


class ManifestTests(unittest.TestCase):
    def test_subsets(self):
        sets = build(Path(__file__).resolve().parents[1] / "data")
        rows = sets["split-v3"]
        self.assertEqual(Counter(r["split"] for r in rows),
                         dict(train=16981, validation=3614, test=3575))
        self.assertEqual(len(sets["split-tray-v5"]), 690)
        groups = {}
        for r in rows:
            self.assertEqual(groups.setdefault(r["group"], r["split"]), r["split"])
        self.assertEqual({r["split"] for r in sets["calibration-v3"]}, {"train"})
