"""Smoke-test the Linux binaries and check their link-time module boundaries."""

import shutil
import subprocess
import sys
from pathlib import Path


if not shutil.which("readelf"):
    sys.exit("ninja check requires readelf (binutils)")

for arg in sys.argv[1:]:
    exe = Path(arg).resolve()
    mode = exe.parent.name
    dynamic = subprocess.check_output(["readelf", "-d", exe], text=True)
    modules = [line for line in dynamic.splitlines() if "(NEEDED)" in line and "libtitan_" in line]
    if bool(modules) != (mode == "dynamic"):
        sys.exit(f"{mode}: unexpected Titan dependencies: {modules}")

    # The module must be found relative to the binary, not the working directory.
    output = subprocess.check_output([exe], cwd="/", text=True)
    if output != "Hello, world!\n":
        sys.exit(f"{mode}: unexpected output: {output!r}")
    print(f"{mode}: OK")
