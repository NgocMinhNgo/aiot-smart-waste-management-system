"""Serial → MQTT bridge: feeds a USB-connected test board into the SmartBin backend.

The board prints lines such as
    IR: CO VAT (50/50)  | Khoang cach: 262.0 cm  | LED: tat
This script turns the ultrasonic distance into the Fill level of one Compartment and
publishes it as docs/contracts/mqtt.md describes:
    smartbin/<station>/online  true (retained; the broker sets false as Last Will)
    smartbin/<station>/fill    {"organic": .., "recyclable": .., "non_recyclable": .., "ts": ..}
The IR state is only logged: without a Label from the camera there is no Sort event to send.

    python serial_bridge.py --port COM5 --depth 30 --compartment organic
    python serial_bridge.py --port - < lines.txt      (read lines from stdin, for testing)
"""
import argparse
import json
import os
import re
import statistics
import sys
import time
from collections import deque
from pathlib import Path

import paho.mqtt.client as mqtt

LABELS = ("organic", "recyclable", "non_recyclable")
FULL_THRESHOLD = 90
DISTANCE_RE = re.compile(r"Khoang cach:\s*(-?\d+(?:\.\d+)?)\s*cm", re.IGNORECASE)
IR_RE = re.compile(r"IR:\s*([^(|]+)", re.IGNORECASE)
REPO_ROOT = Path(__file__).resolve().parents[2]


def load_env(path):
    """Read KEY=value lines of the repo's .env; quotes around a value are removed."""
    values = {}
    if path.is_file():
        for line in path.read_text(encoding="utf-8").splitlines():
            line = line.strip()
            if not line or line.startswith("#") or "=" not in line:
                continue
            key, value = line.split("=", 1)
            values[key.strip()] = value.strip().strip("'\"")
    return values


def fill_percent(distance_cm, depth_cm, min_cm):
    """Distance from the sensor to the top of the waste → percent of the Compartment filled.
    None when the reading is not usable (sensor timeout, too close to measure)."""
    if distance_cm is None or distance_cm < min_cm:
        return None
    level = (depth_cm - distance_cm) / depth_cm * 100
    return int(round(max(0.0, min(100.0, level))))


def should_send(new, last):
    """Contract rule: send when a value moves 5 points or more, becomes or stops being
    null, or crosses the Full threshold, compared with the last value sent."""
    if last is None:
        return True
    for label in LABELS:
        a, b = new[label], last[label]
        if (a is None) != (b is None):
            return True
        if a is None:
            continue
        if abs(a - b) >= 5 or (a >= FULL_THRESHOLD) != (b >= FULL_THRESHOLD):
            return True
    return False


def open_lines(port, baud):
    if port == "-":
        for line in sys.stdin:
            yield line
        return
    import serial  # pyserial; imported here so stdin mode works without it

    while True:
        try:
            with serial.Serial(port, baud, timeout=2) as ser:
                print(f"[serial] opened {port} @ {baud}")
                while True:
                    raw = ser.readline()
                    if raw:
                        yield raw.decode("utf-8", errors="replace")
        except serial.SerialException as error:
            print(f"[serial] {error}. Is the Arduino Serial Monitor still open? Retrying in 3 s")
            time.sleep(3)


def main():
    env = load_env(REPO_ROOT / ".env")
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", default="COM5", help="serial port, or - to read stdin")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--host", default="127.0.0.1", help="MQTT broker host")
    parser.add_argument("--mqtt-port", type=int, default=int(env.get("MQTT_PORT") or 1883))
    parser.add_argument("--username", default=env.get("MQTT_USERNAME", ""))
    parser.add_argument("--password", default=env.get("MQTT_PASSWORD", ""))
    parser.add_argument("--station", default=env.get("STATION_ID") or "sb-01")
    parser.add_argument("--compartment", choices=LABELS, default="organic",
                        help="Compartment the ultrasonic sensor watches")
    parser.add_argument("--depth", type=float, default=30.0,
                        help="distance in cm from the sensor to the bottom of the empty Compartment")
    parser.add_argument("--min-cm", type=float, default=2.0, help="readings below this are invalid")
    parser.add_argument("--window", type=int, default=5, help="median of the last N readings")
    args = parser.parse_args()

    base = f"smartbin/{args.station}"
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=f"serial-bridge-{args.station}")
    if args.username:
        client.username_pw_set(args.username, args.password or None)
    client.will_set(f"{base}/online", "false", qos=1, retain=True)
    state = {"last_sent": None, "current": None}

    def on_connect(c, _userdata, _flags, reason_code, _props):
        if reason_code.is_failure:
            print(f"[mqtt] connect refused: {reason_code}")
            return
        print(f"[mqtt] connected to {args.host}:{args.mqtt_port} as station {args.station}")
        c.publish(f"{base}/online", "true", qos=1, retain=True)
        state["last_sent"] = None  # contract: one full fill message after every (re)connect
        if state["current"] is not None:
            publish_fill(state["current"])

    def publish_fill(fill):
        payload = dict(fill, ts=int(time.time()))
        client.publish(f"{base}/fill", json.dumps(payload), qos=1, retain=True)
        state["last_sent"] = dict(fill)
        print(f"[mqtt] fill {json.dumps(payload)}")

    client.on_connect = on_connect
    client.reconnect_delay_set(1, 10)
    client.connect_async(args.host, args.mqtt_port, keepalive=30)
    client.loop_start()

    readings = deque(maxlen=max(1, args.window))
    last_ir = None
    try:
        for line in open_lines(args.port, args.baud):
            ir = IR_RE.search(line)
            if ir:
                ir_state = ir.group(1).strip()
                if ir_state != last_ir:
                    print(f"[ir] {ir_state}")
                    last_ir = ir_state
            match = DISTANCE_RE.search(line)
            if not match:
                continue
            distance = float(match.group(1))
            readings.append(distance if distance >= args.min_cm else None)
            valid = [r for r in readings if r is not None]
            smoothed = statistics.median(valid) if len(valid) * 2 > len(readings) else None
            fill = {label: None for label in LABELS}
            fill[args.compartment] = fill_percent(smoothed, args.depth, args.min_cm)
            state["current"] = fill
            if client.is_connected() and should_send(fill, state["last_sent"]):
                publish_fill(fill)
    except KeyboardInterrupt:
        pass
    finally:
        if client.is_connected():
            client.publish(f"{base}/online", "false", qos=1, retain=True).wait_for_publish(3)
        client.loop_stop()
        client.disconnect()
        print("[bridge] stopped")


if __name__ == "__main__":
    os.environ.setdefault("PYTHONUNBUFFERED", "1")
    main()
