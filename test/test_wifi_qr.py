"""Real QR round-trip + malformed WLAN payloads."""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
quirc = root / 'components/quirc/lib'
generator = root / '.pio/libdeps/tab5/M5GFX/src/lgfx/utility'
with tempfile.TemporaryDirectory() as temp:
    objects = []
    for source in [*quirc.glob('*.c'), generator / 'lgfx_qrcode.c']:
        obj = Path(temp) / (source.stem + '.o')
        subprocess.run([os.getenv('CC', 'cc'), '-std=c11', '-O1', '-g', '-fsanitize=address,undefined',
                        '-c', str(source), '-o', str(obj)], check=True)
        objects.append(str(obj))
    executable = str(Path(temp) / 'test_wifi_qr')
    subprocess.run([os.getenv('CXX', 'c++'), '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-Wall', '-Wextra', '-Werror', f'-I{root / "include"}', f'-I{quirc}', f'-I{generator}',
                    str(root / 'test/test_wifi_qr.cpp'), *objects, '-o', executable], check=True)
    subprocess.run([executable], check=True)
