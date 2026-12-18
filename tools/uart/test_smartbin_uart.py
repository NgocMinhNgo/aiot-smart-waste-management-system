"""Run from this folder: python -m unittest -v"""
import unittest

import smartbin_uart as uart

# The same frames are asserted by the firmware tests (firmware/test/native/test_frame.cpp)
# and printed in docs/contracts/uart.md.
REFERENCE = {
    b"$CLS,17-42*5D\n": {"type": "CLS", "eventId": "17-42"},
    b"$RES,17-42,recyclable,870,412*69\n": {
        "type": "RES", "eventId": "17-42", "label": "recyclable", "confidencePermille": 870, "elapsedMs": 412},
    b"$RES,17-44,non_recyclable,1000,0*66\n": {
        "type": "RES", "eventId": "17-44", "label": "non_recyclable", "confidencePermille": 1000, "elapsedMs": 0},
    b"$RES,17-45,organic,0,4294967295*2C\n": {
        "type": "RES", "eventId": "17-45", "label": "organic", "confidencePermille": 0, "elapsedMs": 4294967295},
    b"$ERR,17-42,camera*71\n": {"type": "ERR", "eventId": "17-42", "code": "camera"},
    b"$ERR,17-43,busy*74\n": {"type": "ERR", "eventId": "17-43", "code": "busy"},
    b"$PNG*59\n": {"type": "PNG"},
    b"$PON,1,baseline-v2-evalfix@da0fa2148eac*4C\n": {
        "type": "PON", "protocol": 1, "modelVersion": "baseline-v2-evalfix@da0fa2148eac"},
}


class CodecTest(unittest.TestCase):
    def test_reference_frames_parse(self):
        for frame, expected in REFERENCE.items():
            with self.subTest(frame=frame):
                self.assertEqual(uart.parse(frame), expected)

    def test_encoders_produce_the_reference_frames(self):
        self.assertEqual(uart.classify("17-42"), b"$CLS,17-42*5D\n")
        self.assertEqual(uart.result("17-42", "recyclable", 870, 412), b"$RES,17-42,recyclable,870,412*69\n")
        self.assertEqual(uart.error("17-42", "camera"), b"$ERR,17-42,camera*71\n")
        self.assertEqual(uart.ping(), b"$PNG*59\n")
        self.assertEqual(uart.pong("baseline-v2-evalfix@da0fa2148eac"),
                         b"$PON,1,baseline-v2-evalfix@da0fa2148eac*4C\n")

    def test_invalid_frames_are_dropped(self):
        for line in (
            b"", b"$", b"CLS,17-42*5D", b"$CLS,17-42*5E", b"$CLS,17-42*5d", b"$CLS,17-42", b"$CLS,17-42*5",
            b"$CLS,*5D", b"$CLS,17 42*7D", b"$CLS,17-42,extra*00", b"$XYZ,17-42*00",
            uart.encode("RES", "17-42", "plastic", "870", "412"),
            uart.encode("RES", "17-42", "recyclable", "1001", "412"),
            uart.encode("RES", "17-42", "recyclable", "87.0", "412"),
            uart.encode("RES", "17-42", "recyclable", "-1", "412"),
            uart.encode("RES", "17-42", "recyclable", "870", "4294967296"),
            uart.encode("RES", "17-42", "recyclable", "870"),
            uart.encode("CLS", "A" * 24),
            uart.encode("ERR", "17-42", "bad code"),
            uart.encode("PON", "256", "x"),
            uart.encode("PNG", "x"),
            b"$CLS,17-42\xff*5D",
        ):
            with self.subTest(line=line):
                self.assertIsNone(uart.parse(line))

    def test_a_flipped_bit_never_yields_a_different_valid_frame(self):
        frame = bytearray(uart.result("17-42", "recyclable", 870, 412).rstrip(b"\n"))
        for index in range(len(frame)):
            for bit in range(8):
                damaged = bytearray(frame)
                damaged[index] ^= 1 << bit
                with self.subTest(index=index, bit=bit):
                    self.assertIsNone(uart.parse(bytes(damaged)))

    def test_encoders_refuse_invalid_fields(self):
        for call in (lambda: uart.classify(""), lambda: uart.classify("a,b"), lambda: uart.classify("A" * 24),
                     lambda: uart.result("1-1", "glass", 1, 1), lambda: uart.result("1-1", "organic", 1001, 1),
                     lambda: uart.error("1-1", "no good"), lambda: uart.pong("x" * 40)):
            with self.assertRaises(ValueError):
                call()


class LineReaderTest(unittest.TestCase):
    def test_reassembles_split_frames_and_resyncs(self):
        reader = uart.LineReader()
        stream = b"noise\r\n" + b"$CLS,17-4" + b"$CLS,17-42*5D\r\n" + b"junk$PNG*59\n" + b"$" + b"x" * 200 + b"\n$PNG*59\n"
        lines = []
        for start in range(0, len(stream), 7):
            lines.extend(reader.feed(stream[start:start + 7]))
        self.assertEqual([uart.parse(line) for line in lines],
                         [{"type": "CLS", "eventId": "17-42"}, {"type": "PNG"}, {"type": "PNG"}])


class Loopback:
    """Byte pipe between DevkitSim and a CameraSim driven on every write."""

    def __init__(self, camera, clock):
        self.camera, self.clock = camera, clock
        self.reader = uart.LineReader()
        self.pending = bytearray()
        self.sent = []
        self.inject = []  # extra bytes delivered before the camera's answer

    def write(self, data):
        self.sent.append(bytes(data))
        if self.inject:
            self.pending.extend(self.inject.pop(0))
        for line in self.reader.feed(data):
            reply = self.camera.handle(line)
            if reply:
                self.pending.extend(reply)

    def read(self, size):
        self.clock.now += 0.05
        chunk, self.pending = bytes(self.pending[:size]), self.pending[size:]
        return chunk


class Clock:
    now = 0.0

    def __call__(self):
        return self.now


class SimulatorTest(unittest.TestCase):
    def link(self, decide, **options):
        clock = Clock()
        camera = uart.CameraSim(decide, clock=clock, **options)
        port = Loopback(camera, clock)
        return uart.DevkitSim(port, clock=clock), port, camera, clock

    def test_normal_request(self):
        devkit, port, _, _ = self.link(lambda _id: ("organic", 910))
        self.assertEqual(devkit.classify("5-1")["label"], "organic")
        self.assertEqual(port.sent, [uart.classify("5-1")])

    def test_silence_is_retried_once_with_the_same_event_id(self):
        devkit, port, camera, clock = self.link(lambda _id: ("recyclable", 800), drop_every=1)
        self.assertIsNone(devkit.classify("5-2"))
        self.assertEqual(port.sent, [uart.classify("5-2")] * 2)
        self.assertAlmostEqual(clock.now, 4.0, delta=0.2)

    def test_first_request_lost_second_answered(self):
        devkit, port, camera, _ = self.link(lambda _id: ("recyclable", 800), drop_every=2)
        camera.requests = 1  # the next request is the dropped one
        self.assertEqual(devkit.classify("5-3")["label"], "recyclable")
        self.assertEqual(len(port.sent), 2)

    def test_error_ends_the_attempt_and_is_not_remembered(self):
        answers = iter(["camera", ("non_recyclable", 640)])
        devkit, port, _, clock = self.link(lambda _id: next(answers))
        self.assertEqual(devkit.classify("5-4")["label"], "non_recyclable")
        self.assertEqual(len(port.sent), 2)
        self.assertLess(clock.now, 1.0, "an ERR must not wait for the 2 s timeout")

    def test_stale_answer_for_an_older_event_is_ignored(self):
        devkit, port, _, _ = self.link(lambda _id: ("organic", 910))
        port.inject.append(uart.result("5-0", "recyclable", 999, 10))
        self.assertEqual(devkit.classify("5-5")["label"], "organic")

    def test_repeated_request_gets_the_stored_answer_without_a_new_photo(self):
        calls = []

        def decide(event_id):
            calls.append(event_id)
            return "organic", 500 + len(calls)

        camera = uart.CameraSim(decide)
        first = camera.handle(uart.classify("9-1"))
        self.assertEqual(camera.handle(uart.classify("9-1")), first)
        self.assertEqual(calls, ["9-1"])
        self.assertNotEqual(camera.handle(uart.classify("9-2")), first)

    def test_ping(self):
        camera = uart.CameraSim(lambda _id: ("organic", 1), model_version="fake")
        self.assertEqual(camera.handle(uart.ping()), b"$PON,1,fake*69\n")
        self.assertIsNone(camera.handle(b"$CLS,17-42*00"))


if __name__ == "__main__":
    unittest.main()
