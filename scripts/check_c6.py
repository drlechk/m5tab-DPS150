"""Reject a missing, corrupt or substituted C6 application before packaging."""
import hashlib
from pathlib import Path
import struct

SHA256 = "639f0c190df1ad2a428ce3b7d0c8b88096a914e8a711a99606dbdd986efabede"

def check(data):
    if (len(data) != 1386048 or data[0] != 0xe9 or struct.unpack_from("<H", data, 12)[0] != 13 or
        struct.unpack_from("<I", data, 32)[0] != 0xabcd5432 or
        data[80:112].split(b"\0")[0] != b"eh_cp_wifi_sta" or
        hashlib.sha256(data).hexdigest() != SHA256):
        raise ValueError("Invalid ESP32-C6 ESP-Hosted 3.0.7 application image")

if "Import" in globals():
    Import("env")
    image = Path(env.subst("$PROJECT_DIR")) / "assets/esp32c6-v3.0.7.bin"
    check(image.read_bytes())
    env.Depends("$BUILD_DIR/src/network/hosted_firmware.S.o", str(image))
elif __name__ == "__main__":
    root = Path(__file__).resolve().parents[1]
    image = (root / "assets/esp32c6-v3.0.7.bin").read_bytes()
    check(image)
    if (root / ".pio/build/tab5/firmware.bin").read_bytes().count(image) != 1:
        raise ValueError("Expected one embedded C6 application in the P4 binary")
    print("C6 3.0.7 application, SHA-256 and embedded copy verified.")
