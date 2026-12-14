"""Collect photos of the Tray from the camera board's capture firmware.

Flash `pio run -d firmware/camera -e capture -t upload`, read the board's address from its
serial log, then, from smartbin-ai:

    python -m smartbin.collect --board http://192.168.1.50 --session day01 --object b001 \\
        --suggest recyclable --bucket dev --item-type PET_bottle

Each photo is stored as data/tray/images/<session>/<object>/NN.jpg and gets a row in
data/tray/review.csv with the label you suggest. The reviewer then completes `decision`,
`label` and `reason`; the split commands in data/README.md refuse the sheet until they do.

Empty Tray, several Items, a hand or an unknown thing belong to the reject test set, which
is kept apart from the three Labels and checked with `python -m smartbin.reject`:

    python -m smartbin.collect --board http://192.168.1.50 --session val01 --bucket real_validation \\
        --reject empty --note "lights on"
"""
import argparse
import csv
import hashlib
import io
import json
import os
import re
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path

from PIL import Image, UnidentifiedImageError

from . import LABELS
from .data import FIELDS, REJECT_FIELDS, REJECT_KINDS, read_csv, safe_path

PACKAGE_ROOT = Path(__file__).resolve().parents[1]
BUCKETS = ("dev", "real_validation", "real_test")
SIZES = ("qvga", "vga", "svga")
MODEL_SIZE = "qvga"  # what the on-chip firmware feeds the model
ID = re.compile(r"[A-Za-z0-9][A-Za-z0-9_-]{0,31}")
NUMBERED = re.compile(r"(\d+)\.jpg")
MAX_BYTES = 2 * 1024 * 1024


class CollectError(Exception):
    """Something the operator has to fix; the message says what."""


def board_get(board, path, token="", timeout=8.0):
    """GET from the capture firmware. Returns (body, headers)."""
    request = urllib.request.Request(board.rstrip("/") + path, headers={"X-SmartBin-Token": token} if token else {})
    try:
        with urllib.request.urlopen(request, timeout=timeout) as response:
            body = response.read(MAX_BYTES + 1)
            return body, dict(response.headers)
    except urllib.error.HTTPError as error:
        if error.code == 401:
            raise CollectError("The board wants a token: pass --token or set CAPTURE_TOKEN, as in its .env") from error
        raise CollectError(f"The board answered HTTP {error.code} for {path}") from error
    except (urllib.error.URLError, TimeoutError, OSError) as error:
        raise CollectError(f"Cannot reach the board at {board}: {getattr(error, 'reason', error)}") from error


def check_jpeg(payload):
    """Return (width, height), or raise when the bytes are not one whole JPEG."""
    if len(payload) > MAX_BYTES:
        raise CollectError("The board sent more than 2 MiB: not a photo from the capture firmware")
    try:
        with Image.open(io.BytesIO(payload), formats=["JPEG"]) as image:
            size = image.size
            image.load()  # decodes everything: a cut-off transfer fails here
    except (UnidentifiedImageError, OSError, SyntaxError, ValueError) as error:
        raise CollectError("The board did not send a valid JPEG") from error
    return size


def check_id(name, value):
    if not ID.fullmatch(value or ""):
        raise CollectError(f"{name} must be 1-32 characters from A-Z a-z 0-9 _ - and start with a letter or digit")


def next_number(folder):
    numbers = [int(match.group(1)) for match in map(NUMBERED.fullmatch, os.listdir(folder)) if match] if folder.is_dir() else []
    return max(numbers, default=0) + 1


def append_row(sheet, fields, row):
    new = not sheet.exists()
    sheet.parent.mkdir(parents=True, exist_ok=True)
    with sheet.open("a", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=fields)
        if new:
            writer.writeheader()
        writer.writerow(row)


def sheet_rows(sheet, fields):
    if not sheet.exists():
        return []
    rows = read_csv(sheet)
    if rows and tuple(rows[0]) != fields:
        raise CollectError(f"{sheet} does not have the columns {', '.join(fields)}")
    return rows


def check_sheets(root, session, bucket, obj="", suggest=""):
    """The split refuses an object or a session that sits in two buckets: catch that now,
    while the Item is still on the Tray, not days later. Reject photos follow the same rule,
    so a threshold is never chosen and tested on the same session."""
    labelled = [row for row in sheet_rows(root / "review.csv", FIELDS) if row["source"] == "tray"]
    for row in (*labelled, *sheet_rows(root / "reject.csv", REJECT_FIELDS)):
        if row["session_id"] == session and row["bucket"] != bucket:
            raise CollectError(f"Session {session} is already in bucket {row['bucket']}: a session stays in one bucket")
    for row in labelled if obj else ():
        if row["object_id"] == obj and row["bucket"] != bucket:
            raise CollectError(f"Object {obj} is already in bucket {row['bucket']}: an object stays in one bucket")
        if row["object_id"] == obj and row["suggested_label"] != suggest:
            raise CollectError(f"Object {obj} was suggested as {row['suggested_label']!r} before: one object, one Label")


def collect(board, root, session, shots, *, obj="", bucket="", suggest="", item_type="", source_label="",
            reject="", note="", size=MODEL_SIZE, token="", wait=lambda number: True, log=print):
    """Take up to `shots` photos. `wait(number)` returns False to stop early. Returns the saved paths."""
    root = Path(root)
    check_id("--session", session)
    if size not in SIZES:
        raise CollectError(f"--size must be one of {', '.join(SIZES)}")
    if bucket not in BUCKETS:
        raise CollectError(f"--bucket must be one of {', '.join(BUCKETS)}")
    if reject:
        if reject not in REJECT_KINDS:
            raise CollectError(f"--reject must be one of {', '.join(REJECT_KINDS)}")
        check_sheets(root, session, bucket)
        relative_folder = f"reject/{session}/{reject}"
    else:
        check_id("--object", obj)
        if suggest not in LABELS:
            raise CollectError(f"--suggest must be one of {', '.join(LABELS)}")
        check_sheets(root, session, bucket, obj, suggest)
        # The review needs to know where a label came from; without a description that is the suggestion.
        source_label = source_label or item_type or suggest
        relative_folder = f"images/{session}/{obj}"
    folder = safe_path(root, relative_folder)

    saved = []
    previous = None
    for _ in range(shots):
        number = next_number(folder)
        if not wait(number):
            break
        payload, headers = board_get(board, f"/capture?size={size}", token)
        width, height = check_jpeg(payload)
        digest = hashlib.sha256(payload).hexdigest()
        if digest == previous:
            log("  the board sent the same frame again: skipped")
            continue
        previous = digest
        relative = f"{relative_folder}/{number:02}.jpg"
        target = safe_path(root, relative)
        target.parent.mkdir(parents=True, exist_ok=True)
        with target.open("xb") as stream:
            stream.write(payload)
        if reject:
            append_row(root / "reject.csv", REJECT_FIELDS,
                       dict(path=relative, session_id=session, bucket=bucket, kind=reject, note=note))
        else:
            append_row(root / "review.csv", FIELDS, dict(
                path=relative, source="tray", source_label=source_label, item_type=item_type, object_id=obj,
                session_id=session, bucket=bucket, suggested_label=suggest, decision="", label="", reason="",
                duplicate_group=""))
        saved.append(relative)
        log(f"  {relative}  {width}x{height}  {len(payload)} bytes  {headers.get('X-Capture-Ms', '?')} ms")
    return saved


def token_from_env_file(path=None):
    """CAPTURE_TOKEN from the repo's .env, read the way the firmware build reads it
    (firmware/tools/load_env.py): the last assignment wins, one pair of quotes is dropped."""
    path = Path(path) if path else PACKAGE_ROOT.parent / ".env"
    if not path.is_file():
        return ""
    token = ""
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        key, separator, value = line.strip().partition("=")
        if separator and key.strip() == "CAPTURE_TOKEN":
            value = value.strip()
            token = value[1:-1] if len(value) >= 2 and value[0] == value[-1] and value[0] in "\"'" else value
    return token


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--board", required=True, help="address the capture firmware prints, e.g. http://192.168.1.50")
    parser.add_argument("--session", required=True, help="one sitting with fixed light and setup, e.g. day01")
    parser.add_argument("--object", dest="obj", default="", help="the physical Item, e.g. b001; the same Item keeps its ID")
    parser.add_argument("--suggest", default="", help="Label you think it is: " + ", ".join(LABELS))
    parser.add_argument("--bucket", default="",
                        help="dev, real_validation or real_test; fixed per object and per session, also with --reject")
    parser.add_argument("--item-type", default="", help="what it is, e.g. PET_bottle (data/POLICY.md)")
    parser.add_argument("--source-label", default="",
                        help="material or state, in your own words (default: the item type, else the suggestion)")
    parser.add_argument("--reject", default="", help="photo for the reject test set instead: " + ", ".join(REJECT_KINDS))
    parser.add_argument("--note", default="", help="with --reject: what is on the Tray")
    parser.add_argument("--count", type=int, default=5, help="photos to take (default 5)")
    parser.add_argument("--interval", type=float, default=0, help="seconds between photos; 0 waits for Enter")
    parser.add_argument("--size", default=MODEL_SIZE, help="qvga (what the chip sees), vga or svga")
    parser.add_argument("--root", type=Path, default=PACKAGE_ROOT / "data" / "tray")
    parser.add_argument("--token", default=os.environ.get("CAPTURE_TOKEN") or token_from_env_file())
    args = parser.parse_args()
    if args.count < 1 or args.interval < 0:
        parser.error("Use a positive --count and a non-negative --interval")
    if not re.fullmatch(r"https?://[^/\s]+/?", args.board):
        parser.error("--board looks like http://192.168.1.50")

    def wait(number):
        if args.interval:
            time.sleep(args.interval)
            return True
        answer = input(f"Photo {number:02}: turn the Item or change the light, then Enter (q stops) ")
        return answer.strip().lower() != "q"

    try:
        status = json.loads(board_get(args.board, "/", args.token)[0])
        if status.get("mode") != "capture" or not status.get("camera"):
            raise CollectError("That address is not a capture firmware with a working camera")
        print(f"Board {status.get('firmware')}: vflip={status.get('vflip')} hmirror={status.get('hmirror')} "
              f"JPEG quality {status.get('jpegQuality')}")
        if args.size != MODEL_SIZE:
            print(f"Note: {args.size} is not what the on-chip firmware captures ({MODEL_SIZE}).")
        saved = collect(args.board, args.root, args.session, args.count, obj=args.obj, bucket=args.bucket,
                        suggest=args.suggest, item_type=args.item_type, source_label=args.source_label,
                        reject=args.reject, note=args.note, size=args.size, token=args.token, wait=wait)
    except (CollectError, ValueError) as error:
        sys.exit(f"Stopped: {error}")
    except KeyboardInterrupt:
        sys.exit("\nStopped.")
    sheet = "reject.csv" if args.reject else "review.csv"
    print(f"{len(saved)} photo(s) saved under {args.root}; rows added to {sheet}.")
    if saved and not args.reject:
        print("Next: complete decision, label and reason in review.csv, then follow data/README.md.")
    if saved and args.reject:
        print("Next: python -m smartbin.reject (data/README.md) shows how many of these the model would refuse.")


if __name__ == "__main__":
    main()
