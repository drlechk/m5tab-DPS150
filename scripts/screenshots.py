"""Publish only the English captures from the UI and web simulators."""
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
out = root / "docs/screenshots"
sources = {
    "live.ppm": "tablet",
    "offline.ppm": "offline",
    "limit-en.ppm": "current-limit",
    "voltage-en.ppm": "voltage",
    "confirm-en.ppm": "confirm",
    "save-en.ppm": "save",
    "wifi-en.ppm": "access-point",
    "client-en.ppm": "client",
    "bridge.ppm": "bridge",
    "read-only.ppm": "pc-control",
    "program.ppm": "program",
    "settings-en.ppm": "usb",
    "memory-en.ppm": "memory",
    "splash.ppm": "splash",
    "scripts.ppm": "scripts",
    "web-en.png": "web",
    "editor-en.png": "editor",
    "mobile-en.png": "mobile",
}
for capture, name in sources.items():
    subprocess.run(
        ["magick", root / ".pio" / capture, "-strip", out / f"{name}.png"],
        check=True,
    )
