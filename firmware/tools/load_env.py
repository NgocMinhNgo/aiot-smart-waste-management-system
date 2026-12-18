"""PlatformIO pre-build script: compile the repo's .env into the firmware.

docs/architecture/station-design.md: Wi-Fi name and password, Station ID and broker
address come from `.env` at build time. `.env` is git-ignored and `.env.example`
holds placeholders. Each known key becomes the macro SB_<KEY>.

Without a .env the firmware still builds and sorts, but never joins the network.
"""
import re
from pathlib import Path

Import("env")  # noqa: F821  (provided by PlatformIO/SCons)

TEXT_KEYS = ("WIFI_SSID", "WIFI_PASSWORD", "STATION_ID", "MQTT_HOST", "MQTT_USERNAME", "MQTT_PASSWORD", "AI_HOST",
             "CAPTURE_TOKEN")
PORT_KEYS = ("MQTT_PORT", "AI_PORT")
STATION_ID = re.compile(r"[A-Za-z0-9][A-Za-z0-9_-]{0,31}")
PLACEHOLDERS = {"your_wifi_name", "your_wifi_password"}


def read_env(path):
    values = {}
    for number, raw in enumerate(path.read_text(encoding="utf-8-sig").splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        if "=" not in line:
            raise SystemExit(f"{path}:{number}: expected KEY=value")
        key, value = line.split("=", 1)
        value = value.strip()
        if len(value) >= 2 and value[0] == value[-1] and value[0] in "\"'":
            value = value[1:-1]
        values[key.strip()] = value
    return values


env_file = Path(env.subst("$PROJECT_DIR")).resolve().parents[1] / ".env"  # noqa: F821
if env_file.is_file():
    settings = read_env(env_file)
else:
    settings = {}
    print(f"load_env: {env_file} not found. Building without Wi-Fi: the Station sorts but reports nothing.")

if settings.get("WIFI_SSID") in PLACEHOLDERS:
    print("load_env: WIFI_SSID is still the placeholder from .env.example. Building without Wi-Fi.")
    settings["WIFI_SSID"] = settings["WIFI_PASSWORD"] = ""

station = settings.get("STATION_ID", "")
if station and not STATION_ID.fullmatch(station):
    raise SystemExit("load_env: STATION_ID must be 1-32 characters from A-Z a-z 0-9 _ - and start with a letter or digit")

defines = []
for key in TEXT_KEYS:
    value = settings.get(key, "")
    if any(ord(char) < 32 or ord(char) > 126 for char in value) or "\\" in value:
        raise SystemExit(f"load_env: {key} must be printable ASCII without a backslash")
    if value:
        defines.append((f"SB_{key}", env.StringifyMacro(value)))  # noqa: F821
for key in PORT_KEYS:
    value = settings.get(key, "")
    if value:
        if not value.isdigit() or not 0 < int(value) < 65536:
            raise SystemExit(f"load_env: {key} must be a port number")
        defines.append((f"SB_{key}", int(value)))
env.Append(CPPDEFINES=defines)  # noqa: F821
print("load_env: " + (", ".join(name for name, _ in defines) or "no settings"))
