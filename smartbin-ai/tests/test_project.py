import io
import tempfile
import unittest
from pathlib import Path

from PIL import Image

from smartbin.data import build_split
from smartbin.service import create_app

LABELS = ("organic", "recyclable", "non_recyclable")


class SplitTest(unittest.TestCase):
    def test_cross_session_object_cannot_enter_holdout(self):
        rows = [
            dict(path="tray/a.jpg", source="tray", source_label="food", object_id="o1",
                 session_id="s1", bucket="dev", label="organic", duplicate_group="",
                 decision="include", reason="campus accepts"),
            dict(path="tray/b.jpg", source="tray", source_label="food", object_id="o1",
                 session_id="s2", bucket="real_test", label="organic", duplicate_group="",
                 decision="include", reason="campus accepts"),
        ]
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / "tray").mkdir()
            for i, row in enumerate(rows):
                Image.new("RGB", (8, 8), (i * 100, 20, 0)).save(root / row["path"])
            with self.assertRaisesRegex(ValueError, "crosses split buckets"):
                build_split(rows, root, seed=42, allow_unreviewed_near=False)


    def test_holdout_only_manifest(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            rows = []
            for i, label in enumerate(LABELS):
                path = f"{i}.jpg"
                Image.new("RGB", (8, 8), (i * 90, 20, 0)).save(root / path)
                rows.append(dict(path=path, source="tray", source_label=label, label=label,
                                 object_id=f"o{i}", session_id="new-session", bucket="real_test",
                                 decision="include", reason="fixture", duplicate_group=""))
            split = build_split(rows, root)
            self.assertEqual({row["split"] for row in split}, {"real_test"})
            self.assertEqual({row["label"] for row in split}, set(LABELS))


class ExternalEvaluationTest(unittest.TestCase):
    def test_external_holdout_checks_reused_assets_and_ids(self):
        from smartbin.evaluate import check_external_rows

        trained = [dict(path="train.jpg", source="tray", sha256="a", object_id="o1", session_id="s1")]
        external = dict(path="other.jpg", source="tray", sha256="b", object_id="o2", session_id="s2")
        check_external_rows(trained, [external])
        for field, value in (("sha256", "a"), ("object_id", "o1"), ("session_id", "s1")):
            with self.subTest(field=field), self.assertRaisesRegex(ValueError, field):
                check_external_rows(trained, [external | {field: value}])


class ContractTest(unittest.TestCase):
    def test_jpeg_response_and_invalid_request(self):
        from fastapi.testclient import TestClient
        pixels = io.BytesIO()
        Image.new("RGB", (16, 16)).save(pixels, "JPEG")

        def predictor(image):
            self.assertEqual(image.mode, "RGB")
            return "organic", 0.81

        with TestClient(create_app(predictor, "test-model")) as client:
            response = client.post("/predict?eventId=evt-001", content=pixels.getvalue(),
                                   headers={"Content-Type": "image/jpeg"})
            self.assertEqual(response.status_code, 200, response.text)
            self.assertEqual(response.json(), dict(label="organic", confidence=0.81,
                                                 eventId="evt-001", modelVersion="test-model"))
            response = client.post("/predict?eventId=evt-002", content=b"bad",
                                   headers={"Content-Type": "image/jpeg"})
            self.assertEqual(response.status_code, 422)
            response = client.post("/predict?eventId=evt-003", content=b"x" * (2 * 1024 * 1024 + 1),
                                   headers={"Content-Type": "image/jpeg"})
            self.assertEqual(response.status_code, 413)
            response = client.post("/predict?eventId=evt-004", content=pixels.getvalue(),
                                   headers={"Content-Type": "application/octet-stream"})
            self.assertEqual(response.status_code, 415)


if __name__ == "__main__":
    unittest.main()
