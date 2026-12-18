"""SmartBin UART link (docs/contracts/uart.md): frame codec and bench simulators.

Codec only needs the standard library. The two simulators talk to a real serial
port and need pyserial (`pip install pyserial`):

    python smartbin_uart.py camera COM5            # PC plays the camera board
    python smartbin_uart.py devkit COM5            # PC plays the DevKit

`camera` lets the DevKit run complete Sort events before the model is on the
ESP32-S3. `devkit` exercises a camera board on its own, with the 2 s timeout
and the single retry the DevKit applies.
"""
import argparse
import itertools
import json
import random
import re
import sys
import time
import urllib.error
import urllib.request

PROTOCOL = 1
BAUD = 115200
FRAME_MAX = 96
CLASSIFY_TIMEOUT_S = 2.0
CLASSIFY_ATTEMPTS = 2
LABELS = ("organic", "recyclable", "non_recyclable")
EVENT_ID = re.compile(r"[0-9A-Za-z-]{1,23}")
TEXT = re.compile(r"[0-9A-Za-z_.:@+-]{1,39}")
NUMBER = re.compile(r"[0-9]{1,10}")


def checksum(body):
    value = 0
    for byte in body.encode("ascii"):
        value ^= byte
    return value


def encode(*fields):
    body = ",".join(fields)
    frame = f"${body}*{checksum(body):02X}\n".encode("ascii")
    if len(frame) > FRAME_MAX:
        raise ValueError(f"Frame longer than {FRAME_MAX} bytes: {body}")
    return frame


def classify(event_id):
    if not EVENT_ID.fullmatch(event_id):
        raise ValueError(f"Invalid eventId: {event_id!r}")
    return encode("CLS", event_id)


def result(event_id, label, confidence_permille, elapsed_ms):
    if (not EVENT_ID.fullmatch(event_id) or label not in LABELS
            or not 0 <= confidence_permille <= 1000 or not 0 <= elapsed_ms <= 0xFFFFFFFF):
        raise ValueError("Invalid result fields")
    return encode("RES", event_id, label, str(confidence_permille), str(elapsed_ms))


def error(event_id, code):
    if not EVENT_ID.fullmatch(event_id) or not TEXT.fullmatch(code):
        raise ValueError("Invalid error fields")
    return encode("ERR", event_id, code)


def ping():
    return encode("PNG")


def pong(model_version):
    if not TEXT.fullmatch(model_version):
        raise ValueError(f"Invalid model version: {model_version!r}")
    return encode("PON", str(PROTOCOL), model_version)


def parse(line):
    """Return the frame as a dict, or None when the line is not a valid frame."""
    if isinstance(line, (bytes, bytearray)):
        try:
            line = bytes(line).decode("ascii")
        except UnicodeDecodeError:
            return None
    line = line.rstrip("\r\n")
    if len(line) + 1 > FRAME_MAX or len(line) < 6 or line[0] != "$" or line[-3] != "*":
        return None
    body, digits = line[1:-3], line[-2:]
    if not re.fullmatch(r"[0-9A-F]{2}", digits) or checksum(body) != int(digits, 16):
        return None
    fields = body.split(",")
    kind, rest = fields[0], fields[1:]
    if kind == "CLS" and len(rest) == 1 and EVENT_ID.fullmatch(rest[0]):
        return {"type": "CLS", "eventId": rest[0]}
    if (kind == "RES" and len(rest) == 4 and EVENT_ID.fullmatch(rest[0]) and rest[1] in LABELS
            and NUMBER.fullmatch(rest[2]) and int(rest[2]) <= 1000
            and NUMBER.fullmatch(rest[3]) and int(rest[3]) <= 0xFFFFFFFF):
        return {"type": "RES", "eventId": rest[0], "label": rest[1],
                "confidencePermille": int(rest[2]), "elapsedMs": int(rest[3])}
    if kind == "ERR" and len(rest) == 2 and EVENT_ID.fullmatch(rest[0]) and TEXT.fullmatch(rest[1]):
        return {"type": "ERR", "eventId": rest[0], "code": rest[1]}
    if kind == "PNG" and not rest:
        return {"type": "PNG"}
    if (kind == "PON" and len(rest) == 2 and NUMBER.fullmatch(rest[0]) and int(rest[0]) <= 255
            and TEXT.fullmatch(rest[1])):
        return {"type": "PON", "protocol": int(rest[0]), "modelVersion": rest[1]}
    return None


class LineReader:
    """Reassemble frames from a byte stream: resync on '$', drop overlong input."""

    def __init__(self):
        self._buffer = bytearray()
        self._synced = False

    def feed(self, data):
        lines = []
        for byte in data:
            if byte == 0x24:  # '$' always starts a new frame
                self._buffer = bytearray(b"$")
                self._synced = True
            elif not self._synced:
                continue
            elif byte == 0x0A:
                lines.append(bytes(self._buffer))
                self._synced = False
            elif byte != 0x0D:
                self._buffer.append(byte)
                if len(self._buffer) >= FRAME_MAX:
                    self._synced = False
        return lines


class CameraSim:
    """Camera-board side of the contract. `decide(event_id)` returns (label, permille) or an error code."""

    def __init__(self, decide, model_version="sim", drop_every=0, clock=time.monotonic):
        self.decide = decide
        self.model_version = model_version
        self.drop_every = drop_every
        self.clock = clock
        self.requests = 0
        self.last = None  # (eventId, RES frame): only successful answers are kept

    def handle(self, line):
        """One received line -> bytes to send back, or None for silence."""
        frame = parse(line)
        if frame is None:
            return None
        if frame["type"] == "PNG":
            return pong(self.model_version)
        if frame["type"] != "CLS":
            return None
        event_id = frame["eventId"]
        if self.last and self.last[0] == event_id:
            return self.last[1]  # a retry of an answered event: no new photo
        self.requests += 1
        if self.drop_every and self.requests % self.drop_every == 0:
            return None
        started = self.clock()
        answer = self.decide(event_id)
        if isinstance(answer, str):
            return error(event_id, answer)
        label, permille = answer
        reply = result(event_id, label, permille, int((self.clock() - started) * 1000))
        self.last = (event_id, reply)
        return reply


class DevkitSim:
    """DevKit side: one request at a time, 2 s timeout, one retry, stale answers ignored."""

    def __init__(self, port, timeout=CLASSIFY_TIMEOUT_S, attempts=CLASSIFY_ATTEMPTS, clock=time.monotonic):
        self.port = port
        self.timeout = timeout
        self.attempts = attempts
        self.clock = clock
        self.reader = LineReader()

    def classify(self, event_id):
        """Return the RES frame dict, or None when the outcome would be Rejected / no_label."""
        for _ in range(self.attempts):
            self.port.write(classify(event_id))
            deadline = self.clock() + self.timeout
            failed = False
            while not failed and self.clock() < deadline:
                for line in self.reader.feed(self.port.read(64)):
                    frame = parse(line)
                    if frame is None or frame.get("eventId") != event_id:
                        continue  # noise, or an answer to an older event
                    if frame["type"] == "RES":
                        return frame
                    if frame["type"] == "ERR":
                        failed = True
                        break
        return None


def api_decider(url, image_path):
    """Plan B on the bench: ask the laptop FastAPI service with a JPEG from disk."""
    payload = open(image_path, "rb").read()

    def decide(event_id):
        request = urllib.request.Request(f"{url}?eventId={event_id}", data=payload, method="POST",
                                         headers={"Content-Type": "image/jpeg"})
        try:
            with urllib.request.urlopen(request, timeout=1.5) as response:
                answer = json.load(response)
        except (urllib.error.URLError, TimeoutError, ValueError):
            return "net"
        if answer.get("eventId") != event_id or answer.get("label") not in LABELS:
            return "model"
        return answer["label"], round(float(answer["confidence"]) * 1000)

    return decide


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("role", choices=("camera", "devkit"))
    parser.add_argument("port", help="serial port of the USB-UART adapter, e.g. COM5 or /dev/ttyUSB0")
    parser.add_argument("--label", choices=(*LABELS, "random", "cycle"), default="cycle",
                        help="camera: what to answer (default: cycle through the three labels)")
    parser.add_argument("--confidence", type=int, default=870, help="camera: confidence in per mille")
    parser.add_argument("--delay-ms", type=int, default=300, help="camera: simulated inference time")
    parser.add_argument("--drop-every", type=int, default=0,
                        help="camera: stay silent on every Nth request to exercise the timeout path")
    parser.add_argument("--api", help="camera: FastAPI /predict URL to ask instead of faking (needs --image)")
    parser.add_argument("--image", help="camera: JPEG file sent to --api")
    parser.add_argument("--interval", type=float, default=0,
                        help="devkit: seconds between requests; 0 waits for Enter")
    args = parser.parse_args()
    if not 0 <= args.confidence <= 1000 or args.delay_ms < 0 or args.drop_every < 0:
        parser.error("Use confidence 0..1000, a non-negative delay and a non-negative drop interval")
    if bool(args.api) != bool(args.image):
        parser.error("--api and --image go together")
    try:
        import serial
    except ImportError:
        sys.exit("Install pyserial first: python -m pip install pyserial")
    port = serial.Serial(args.port, BAUD, timeout=0.05)

    if args.role == "camera":
        cycle = itertools.cycle(LABELS)

        def fake(_event_id):
            time.sleep(args.delay_ms / 1000)
            label = {"random": lambda: random.choice(LABELS), "cycle": lambda: next(cycle)}.get(
                args.label, lambda: args.label)()
            return label, args.confidence

        sim = CameraSim(api_decider(args.api, args.image) if args.api else fake,
                        model_version="pc-api" if args.api else "pc-fake", drop_every=args.drop_every)
        reader = LineReader()
        print(f"Camera simulator on {args.port}. Ctrl+C to stop.")
        while True:
            for line in reader.feed(port.read(64)):
                reply = sim.handle(line)
                print("<-", line.decode("ascii", "replace"), "| ->",
                      reply.decode("ascii").strip() if reply else "(silence)")
                if reply:
                    port.write(reply)

    sim = DevkitSim(port)
    print(f"DevKit simulator on {args.port}. Ctrl+C to stop.")
    for sequence in itertools.count(1):
        if args.interval:
            time.sleep(args.interval)
        else:
            input("Enter = classify ")
        event_id = f"sim-{sequence}"
        started = time.monotonic()
        frame = sim.classify(event_id)
        elapsed = int((time.monotonic() - started) * 1000)
        if frame:
            print(f"{event_id}: {frame['label']} {frame['confidencePermille'] / 10:.1f}% "
                  f"(camera {frame['elapsedMs']} ms, round trip {elapsed} ms)")
        else:
            print(f"{event_id}: no_label after {elapsed} ms")


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
