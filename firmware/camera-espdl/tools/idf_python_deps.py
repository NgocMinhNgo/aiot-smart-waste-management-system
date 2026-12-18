"""PlatformIO pre-build step: PyYAML for the ESP-DL build scripts.

While CMake configures, ESP-DL runs a Python script that imports `yaml`. A plain ESP-IDF
install has PyYAML; the Python environment PlatformIO creates for ESP-IDF does not, and
PlatformIO rebuilds that environment itself, so nothing can be added to it reliably.
Instead the package goes into the project's own .pio folder, and CMakeLists.txt puts that
folder on PYTHONPATH for the configure step (PlatformIO clears the variable before CMake).

Not used when building with idf.py.
"""
import os
import subprocess

Import("env")  # noqa: F821  (provided by PlatformIO/SCons)

target = os.path.join(env.subst("$PROJECT_DIR"), ".pio", "python-deps")  # noqa: F821
if not os.path.isdir(os.path.join(target, "yaml")):
    print("idf_python_deps: installing PyYAML into " + target)
    subprocess.check_call([
        env.subst("$PYTHONEXE"), "-m", "pip", "install", "--quiet", "--disable-pip-version-check",  # noqa: F821
        "--target", target, "pyyaml",
    ])
