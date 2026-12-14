"""End-to-end run on tiny synthetic images: review -> split -> train -> evaluate -> export.

It checks that the commands still fit together. The synthetic images say nothing about accuracy.
"""
import importlib.util
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from PIL import Image

PACKAGE_ROOT = Path(__file__).resolve().parents[1]


def run(*arguments):
    result = subprocess.run([sys.executable, "-m", *map(str, arguments)], cwd=PACKAGE_ROOT,
                            capture_output=True, text=True, timeout=600)
    if result.returncode:
        raise AssertionError(f"{' '.join(map(str, arguments))}\n{result.stdout}\n{result.stderr}")
    return result.stdout


class SmokePipelineTest(unittest.TestCase):
    def test_synthetic_run_from_review_to_export(self):
        with tempfile.TemporaryDirectory() as folder:
            out = Path(folder) / "smoke"
            raw, split = out / "raw", out / "split.csv"
            run("smartbin.smoke", "--out", out)
            run("smartbin.data", "--root", raw, "near", out / "review.csv", "--out", out / "near.csv")
            audit = json.loads(run("smartbin.data", "--root", raw, "split", out / "review.csv",
                                   "--near-review", out / "near.csv", "--seed", 42, "--out", split))
            self.assertEqual(sum(audit["counts"].values()), 42)
            self.assertEqual({key.split(" / ")[0] for key in audit["counts"]},
                             {"train", "validation", "real_validation", "real_test"})

            run("smartbin.train", "--config", out / "config.json", "--manifest", split, "--root", raw,
                "--out", out / "model")
            for name in ("best.pt", "last.pt", "run.json", "history.jsonl"):
                self.assertTrue((out / "model" / name).is_file(), name)

            run("smartbin.evaluate", "--checkpoint", out / "model/best.pt", "--manifest", split, "--root", raw,
                "--split", "validation", "--sweep", "--out", out / "eval-validation")
            report = json.loads((out / "eval-validation/metrics.json").read_text(encoding="utf-8"))
            self.assertEqual(report["samples"], 9)
            self.assertEqual(len(report["threshold_sweep"]), 9)
            self.assertEqual(report["one_frame_per_object"]["samples"], 9)

            run("smartbin.evaluate", "--checkpoint", out / "model/best.pt", "--manifest", split, "--root", raw,
                "--split", "real_test", "--threshold", "0.5", "--out", out / "eval-test")
            report = json.loads((out / "eval-test/metrics.json").read_text(encoding="utf-8"))
            self.assertEqual(report["samples"], 3)
            self.assertIn("routing", report)

            # Photos that show no single Item: how often would this checkpoint refuse them?
            sheet = out / "reject.csv"
            lines = ["path,session_id,bucket,kind,note"]
            for number, (session, bucket, kind) in enumerate((("session-12", "real_validation", "empty"),
                                                              ("session-12", "real_validation", "hand"),
                                                              ("session-13", "real_test", "multiple"))):
                relative = f"reject/{session}/{kind}/{number:02}.jpg"
                (raw / relative).parent.mkdir(parents=True, exist_ok=True)
                Image.effect_noise((36, 28), 30 + 25 * number).convert("RGB").save(raw / relative, quality=85)
                lines.append(f"{relative},{session},{bucket},{kind},synthetic")
            sheet.write_text("\n".join(lines) + "\n", encoding="utf-8")
            reject = ("smartbin.reject", "--checkpoint", out / "model/best.pt", "--root", raw, "--sheet", sheet,
                      "--training-manifest", split)
            run(*reject, "--split", "real_validation", "--sweep", "--out", out / "reject-validation")
            report = json.loads((out / "reject-validation/metrics.json").read_text(encoding="utf-8"))
            self.assertEqual(report["samples"], 2)
            self.assertEqual(report["kinds"], {"empty": 1, "hand": 1})
            self.assertEqual(sum(report["predicted"].values()), 2)
            self.assertEqual(len(report["threshold_sweep"]), 9)
            self.assertEqual(report["threshold_sweep"][0]["rejected"], 0, "threshold 0 refuses nothing")
            self.assertEqual(len((out / "reject-validation/predictions.csv").read_text(encoding="utf-8").splitlines()), 3)

            run(*reject, "--split", "real_test", "--threshold", "0.5", "--out", out / "reject-test")
            report = json.loads((out / "reject-test/metrics.json").read_text(encoding="utf-8"))
            self.assertEqual((report["samples"], report["rejection"]["samples"]), (1, 1))
            self.assertEqual(report["rejection"]["by_kind"].keys(), {"multiple"})

            def refused(*arguments):
                result = subprocess.run([sys.executable, "-m", *map(str, reject), *map(str, arguments)],
                                        cwd=PACKAGE_ROOT, capture_output=True, text=True, timeout=600)
                self.assertNotEqual(result.returncode, 0, arguments)
                return result.stderr

            # The test bucket is for one final number, not for choosing the threshold.
            self.assertIn("real_validation only", refused("--split", "real_test", "--sweep", "--out", out / "no-1"))
            # A session the model was trained on cannot also judge it.
            sheet.write_text(lines[0] + "\nreject/session-12/empty/00.jpg,session-00,real_validation,empty,\n",
                             encoding="utf-8")
            self.assertIn("Session session-00", refused("--split", "real_validation", "--out", out / "no-2"))
            # Nor can a picture that is in the training manifest.
            known = next((raw / "tray").glob("12-*.jpg"))
            (raw / "reject/copy.jpg").write_bytes(known.read_bytes())
            sheet.write_text(lines[0] + "\nreject/copy.jpg,session-12,real_validation,unknown,\n", encoding="utf-8")
            self.assertIn("also in the training manifest", refused("--split", "real_validation", "--out", out / "no-3"))
            self.assertFalse(any((out / name).exists() for name in ("no-1", "no-2", "no-3")))

            # A changed image must be refused, otherwise the audit trail means nothing.
            victim = next((raw / "tray").glob("*.jpg"))
            victim.write_bytes(victim.read_bytes() + b"\0")
            result = subprocess.run(
                [sys.executable, "-m", "smartbin.evaluate", "--checkpoint", str(out / "model/best.pt"),
                 "--manifest", str(split), "--root", str(raw), "--split", "validation",
                 "--out", str(out / "eval-tampered")],
                cwd=PACKAGE_ROOT, capture_output=True, text=True, timeout=600)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("Image changed after audit", result.stderr)
            victim.write_bytes(victim.read_bytes()[:-1])

            if importlib.util.find_spec("onnx") and importlib.util.find_spec("onnxruntime"):
                run("smartbin.export", "--checkpoint", out / "model/best.pt", "--manifest", split, "--root", raw,
                    "--calibration-count", 9, "--out", out / "onnx")
                meta = json.loads((out / "onnx/metadata.json").read_text(encoding="utf-8"))
                self.assertEqual(meta["input_shape_nchw"], [1, 3, 64, 64])
                self.assertEqual(meta["calibration_samples"], 9)
                self.assertLess(meta["parity_max_abs_logit_diff"], 1e-4)
                self.assertTrue((out / "onnx/golden/00-logits.npy").is_file())


if __name__ == "__main__":
    unittest.main()
