"""Package the verified Tab5 build and the changelog section for one tag."""
from firmware_parts import split, write_binaries
from pathlib import Path
import re
import sys

root = Path(__file__).resolve().parents[1]
version = re.search(r'set\(PROJECT_VER "(\d+\.\d+\.\d+)"\)', (root / "CMakeLists.txt").read_text())[1]
if len(sys.argv) != 2 or sys.argv[1] != "v" + version:
    sys.exit(f"Expected tag v{version}")
log = (root / "CHANGELOG.md").read_text()
section = re.search(r"^## " + re.escape(version) + r"\n(.*?)(?=^## |\Z)", log, re.M | re.S)
if not section or not section[1].strip():
    sys.exit(f"No release notes for {version}")
build = root / ".pio/build/tab5"
app = (build / "firmware.bin").read_bytes()
factory = (build / "firmware.factory.bin").read_bytes()
if app[48:80].split(b"\0")[0] != version.encode() or factory[0x10000:] != app:
    sys.exit("Application version or factory image mismatch")
dest = root / ".pio/release"
dest.mkdir(exist_ok=True)
name = f"DPS-150-Tab5-{version}.factory.bin"
parts = split(factory, version)
for file in ("bootloader.bin", "partitions.bin", "firmware.bin"):
    if parts[file] != (build / file).read_bytes():
        sys.exit(f"Combined image differs from {file}")
(dest / "SHA256SUMS").write_text(write_binaries(dest, {name: factory, **parts}))
(dest / "notes.md").write_text(section[1].strip() + "\n")
