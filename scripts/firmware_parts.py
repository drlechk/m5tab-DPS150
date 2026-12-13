"""Reproduce the individual PlatformIO files from a Tab5 factory image."""
from hashlib import sha256
from pathlib import Path
import struct
import sys


def split(factory, version):
    app = factory[0x10000:]
    boot = factory[0x2000:0x8000]
    if (app[48:80].split(b"\0")[0] != version.encode()
            or any(image[:1] != b"\xe9" or image[12:14] != b"\x12\0" for image in (app, boot))):
        raise ValueError("Unexpected ESP32-P4 firmware or version")
    end = 24
    for _ in range(boot[1]):
        end += 8 + struct.unpack_from("<I", boot, end + 4)[0]
    end = (end // 16 + 1) * 16  # padded checksum, then SHA-256
    if boot[23] != 1 or sha256(boot[:end]).digest() != boot[end:end + 32]:
        raise ValueError("Invalid bootloader digest")
    parts = {
        "bootloader.bin": boot[:end + 32],
        "partitions.bin": factory[0x8000:0x8c00],
        "boot_app0.bin": factory[0xe000:0x10000],
        "firmware.bin": app,
    }
    rebuilt = bytearray(b"\xff" * len(factory))
    for offset, data in zip((0x2000, 0x8000, 0xe000, 0x10000), parts.values()):
        rebuilt[offset:offset + len(data)] = data
    if rebuilt != factory:
        raise ValueError("Unexpected data outside firmware sections")
    return parts


def write_binaries(dest, files):
    hashes = []
    for name, content in files.items():
        (dest / name).write_bytes(content)
        hashes.append(f"{sha256(content).hexdigest()}  {name}\n")
    return "".join(hashes)


if __name__ == "__main__":
    # Supplement an existing release without replacing its original assets.
    image = Path(sys.argv[1])
    version = image.name.removeprefix("DPS-150-Tab5-").removesuffix(".factory.bin")
    sums = write_binaries(image.parent, split(image.read_bytes(), version))
    (image.parent / "PARTS.SHA256").write_text(sums)
