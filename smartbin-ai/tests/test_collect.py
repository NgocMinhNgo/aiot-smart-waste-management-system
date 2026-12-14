"""smartbin.collect against a stand-in for the capture firmware (an HTTP server in this process)."""
import io
import json
import tempfile
import threading
import unittest
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from PIL import Image

from smartbin import LABELS
from smartbin.collect import CollectError, board_get, check_jpeg, collect, token_from_env_file
from smartbin.data import FIELDS, REJECT_FIELDS, build_split, read_csv

TOKEN = "test-only-token"


def jpeg(shade, size=(320, 240)):
    stream = io.BytesIO()
    Image.new("RGB", size, (shade, 255 - shade, 60)).save(stream, "JPEG", quality=90)
    return stream.getvalue()


class Board(BaseHTTPRequestHandler):
    """Speaks the two routes of firmware/camera/src/capture.cpp."""

    token = ""        # non-empty: X-SmartBin-Token must match
    frames = None     # None: a new picture per request; a list: served in order, the last one repeats
    requests = []

    def log_message(self, *_args):
        pass

    def do_GET(self):
        cls = type(self)
        cls.requests.append(self.path)
        if self.path == "/":
            return self.reply(200, "application/json", json.dumps(
                {"firmware": "camera-0.1.0", "mode": "capture", "camera": True, "size": "qvga"}).encode())
        if not self.path.startswith("/capture"):
            return self.reply(404, "text/plain", b"not found\n")
        if cls.token and self.headers.get("X-SmartBin-Token") != cls.token:
            return self.reply(401, "text/plain", b"token required\n")
        if cls.frames is None:
            body = jpeg(10 * len(cls.requests) % 250)
        else:
            body = cls.frames[0] if len(cls.frames) == 1 else cls.frames.pop(0)
        return self.reply(200, "image/jpeg", body, {"X-Capture-Ms": "42"})

    def reply(self, status, kind, body, headers=()):
        self.send_response(status)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        for name, value in dict(headers).items():
            self.send_header(name, value)
        self.end_headers()
        self.wfile.write(body)


class CollectTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.server = ThreadingHTTPServer(("127.0.0.1", 0), Board)
        threading.Thread(target=cls.server.serve_forever, daemon=True).start()
        cls.board = f"http://127.0.0.1:{cls.server.server_address[1]}"

    @classmethod
    def tearDownClass(cls):
        cls.server.shutdown()
        cls.server.server_close()

    def setUp(self):
        Board.token, Board.frames, Board.requests = "", None, []
        self.folder = tempfile.TemporaryDirectory()
        self.root = Path(self.folder.name) / "tray"
        self.addCleanup(self.folder.cleanup)
        self.lines = []

    def take(self, shots=1, **options):
        options.setdefault("obj", "b001")
        options.setdefault("bucket", "dev")
        options.setdefault("suggest", "recyclable")
        return collect(self.board, self.root, options.pop("session", "day01"), shots, log=self.lines.append, **options)

    def sheet(self):
        return read_csv(self.root / "review.csv")

    def test_photos_land_in_session_and_object_folders_with_a_review_row_each(self):
        saved = self.take(3, item_type="PET_bottle", source_label="empty clear bottle")
        self.assertEqual(saved, [f"images/day01/b001/{n:02}.jpg" for n in (1, 2, 3)])
        for relative in saved:
            with Image.open(self.root / relative) as image:
                self.assertEqual((image.format, image.size), ("JPEG", (320, 240)))
        rows = self.sheet()
        self.assertEqual(tuple(rows[0]), FIELDS)
        self.assertEqual(rows[0], dict(
            path="images/day01/b001/01.jpg", source="tray", source_label="empty clear bottle", item_type="PET_bottle",
            object_id="b001", session_id="day01", bucket="dev", suggested_label="recyclable",
            decision="", label="", reason="", duplicate_group=""))
        self.assertEqual([row["path"] for row in rows], saved)
        self.assertTrue(all(path == "/capture?size=qvga" for path in Board.requests))
        self.assertIn("320x240", self.lines[0])

    def test_numbering_continues_and_nothing_is_overwritten(self):
        first = self.take(2)
        before = [(self.root / path).read_bytes() for path in first]
        self.assertEqual(self.take(2), ["images/day01/b001/03.jpg", "images/day01/b001/04.jpg"])
        self.assertEqual([(self.root / path).read_bytes() for path in first], before)
        self.assertEqual(self.take(1, obj="b002"), ["images/day01/b002/01.jpg"])
        self.assertEqual(len(self.sheet()), 5)

    def test_source_label_defaults_to_the_item_type_then_to_the_suggestion(self):
        self.take(1, item_type="banana", suggest="organic", obj="b010")
        self.take(1, suggest="organic", obj="b011")
        self.assertEqual([row["source_label"] for row in self.sheet()], ["banana", "organic"])

    def test_the_operator_can_stop_early(self):
        answers = iter([True, True, False])
        self.assertEqual(len(self.take(5, wait=lambda _number: next(answers))), 2)

    def test_an_object_or_session_cannot_drift_into_another_bucket_or_label(self):
        self.take(1)
        for change, message in ((dict(bucket="real_test"), "Session day01"),
                                (dict(bucket="real_test", session="day02"), "Object b001"),
                                (dict(suggest="organic", session="day02"), "one object, one Label")):
            with self.subTest(change=change), self.assertRaisesRegex(CollectError, message):
                self.take(1, **change)
        self.assertEqual(len(self.sheet()), 1, "a refused run saves nothing")
        self.assertEqual(self.take(1, session="day02"), ["images/day02/b001/01.jpg"])  # same object, another day

    def test_ids_and_choices_are_checked_before_anything_is_fetched(self):
        for options in (dict(session="../x"), dict(session="day 1"), dict(obj=""), dict(obj="a/b"), dict(obj="x" * 33),
                        dict(bucket="test"), dict(bucket="source_holdout"), dict(suggest="glass"), dict(suggest=""),
                        dict(size="uxga"), dict(reject="smoke")):
            with self.subTest(options=options), self.assertRaises(CollectError):
                self.take(1, **options)
        self.assertEqual(Board.requests, [])
        self.assertFalse(self.root.exists())

    def test_a_board_with_a_token_refuses_strangers(self):
        Board.token = TOKEN
        with self.assertRaisesRegex(CollectError, "token"):
            self.take(1)
        with self.assertRaisesRegex(CollectError, "token"):
            self.take(1, token="wrong")
        self.assertFalse((self.root / "review.csv").exists())
        self.assertEqual(self.take(1, token=TOKEN), ["images/day01/b001/01.jpg"])

    def test_the_token_is_read_from_env_like_the_firmware_build_reads_it(self):
        env = Path(self.folder.name) / ".env"
        cases = (("CAPTURE_TOKEN=abc123\n", "abc123"),
                 ("WIFI_SSID=x\n# CAPTURE_TOKEN=commented\nCAPTURE_TOKEN = 'with space #1' \n", "with space #1"),
                 ('CAPTURE_TOKEN="quoted"\nCAPTURE_TOKEN=last-wins\n', "last-wins"),
                 ("CAPTURE_TOKEN=\n", ""),
                 ("WIFI_SSID=x\n", ""))
        for text, expected in cases:
            env.write_text(text, encoding="utf-8")
            with self.subTest(text=text):
                self.assertEqual(token_from_env_file(env), expected)
        self.assertEqual(token_from_env_file(Path(self.folder.name) / "missing.env"), "")

    def test_what_is_not_a_whole_jpeg_is_not_saved(self):
        whole = jpeg(40)
        png = io.BytesIO()
        Image.new("RGB", (8, 8)).save(png, "PNG")
        for name, body in (("html", b"<html>busy</html>"), ("cut off", whole[: len(whole) // 2]), ("png", png.getvalue()),
                           ("empty", b"")):
            Board.frames = [body]
            with self.subTest(name=name), self.assertRaisesRegex(CollectError, "valid JPEG"):
                self.take(1)
        self.assertFalse((self.root / "review.csv").exists())
        self.assertEqual(list(self.root.rglob("*.jpg")), [])
        self.assertEqual(check_jpeg(whole), (320, 240))

    def test_a_repeated_frame_is_skipped(self):
        same = jpeg(90)
        Board.frames = [same, same, jpeg(120), jpeg(150)]
        self.assertEqual(self.take(4), ["images/day01/b001/01.jpg", "images/day01/b001/02.jpg", "images/day01/b001/03.jpg"])
        self.assertTrue(any("same frame" in line for line in self.lines))

    def test_reject_photos_stay_out_of_the_review_sheet(self):
        saved = self.take(2, reject="empty", note="nothing on the Tray", bucket="real_validation", obj="", suggest="")
        self.assertEqual(saved, ["reject/day01/empty/01.jpg", "reject/day01/empty/02.jpg"])
        self.assertFalse((self.root / "review.csv").exists())
        rows = read_csv(self.root / "reject.csv")
        self.assertEqual(tuple(rows[0]), REJECT_FIELDS)
        self.assertEqual(rows[1], dict(path="reject/day01/empty/02.jpg", session_id="day01", bucket="real_validation",
                                       kind="empty", note="nothing on the Tray"))

    def test_reject_photos_keep_their_session_in_one_bucket_too(self):
        self.take(1, session="val01", bucket="real_validation")  # a labelled Item of that session
        with self.assertRaisesRegex(CollectError, "Session val01"):
            self.take(1, session="val01", reject="hand", bucket="real_test", obj="", suggest="")
        self.take(1, session="val01", reject="hand", bucket="real_validation", obj="", suggest="")

        # The other way round: a session that has only reject photos so far.
        self.take(1, session="test01", reject="empty", bucket="real_test", obj="", suggest="")
        with self.assertRaisesRegex(CollectError, "Session test01"):
            self.take(1, session="test01", obj="t001", bucket="dev")
        with self.assertRaisesRegex(CollectError, "Session test01"):
            self.take(1, session="test01", reject="multiple", bucket="real_validation", obj="", suggest="")
        with self.assertRaisesRegex(CollectError, "--bucket"):
            self.take(1, session="other", reject="empty", bucket="", obj="", suggest="")
        self.assertEqual(len(read_csv(self.root / "reject.csv")), 2)

    def test_a_sheet_with_other_columns_is_not_appended_to(self):
        self.root.mkdir(parents=True)
        (self.root / "reject.csv").write_text("path,session_id,kind,note\nreject/a/empty/01.jpg,a,empty,\n", encoding="utf-8")
        with self.assertRaisesRegex(CollectError, "columns"):
            self.take(1, reject="empty", bucket="dev", obj="", suggest="")

    def test_an_unreachable_board_is_reported_plainly(self):
        with self.assertRaisesRegex(CollectError, "Cannot reach the board"):
            collect("http://127.0.0.1:9", self.root, "day01", 1, obj="b001", bucket="dev", suggest="organic")
        with self.assertRaisesRegex(CollectError, "HTTP 404"):
            board_get(self.board, "/nope")

    def test_a_reviewed_sheet_goes_straight_into_the_split(self):
        # One Item per Label in the held-out bucket, as an acceptance session would collect them.
        for index, label in enumerate(LABELS):
            self.take(2, session="accept01", obj=f"t{index:03}", bucket="real_test", suggest=label)
        rows = self.sheet()
        for row in rows:  # what the reviewer fills in
            row.update(decision="include", label=row["suggested_label"], reason="checked on the Tray")
        split = build_split(rows, self.root, allow_unreviewed_near=True)
        self.assertEqual(len(split), 6)
        self.assertEqual({row["split"] for row in split}, {"real_test"})
        self.assertEqual({row["label"] for row in split}, set(LABELS))
        self.assertEqual(len({row["group"] for row in split}), 1, "one session is one group")

        # Until the reviewer has decided, the pipeline refuses the sheet.
        with self.assertRaisesRegex(ValueError, "complete decision and reason"):
            build_split(self.sheet(), self.root)


if __name__ == "__main__":
    unittest.main()
