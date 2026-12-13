"""Check the linked firmware, not just the generated sensor-profile source."""
from pathlib import Path
import os
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
environment = sys.argv[1] if len(sys.argv) > 1 else "tab5"
elf = root / ".pio/build" / environment / "firmware.elf"
nm = root / ".pio/packages/toolchain-riscv32-esp/bin" / (
    "riscv32-esp-elf-nm.exe" if os.name == "nt" else "riscv32-esp-elf-nm")
output = subprocess.check_output([str(nm), "--defined-only", str(elf)], text=True)
symbols = {line.split()[-1] for line in output.splitlines() if line.strip()}
for symbol in ("__wrap_esp_ipa_pipeline_get_config",
               "s_ipa_SC202CS_0_config", "s_ipa_agc_SC202CS_0_config", "s_ipa_awb_SC202CS_0_config"):
    assert symbol in symbols, f"Missing linked camera tuning: {symbol}"
assert not any("test_apps_dummy" in name for name in symbols), "IPA dummy profile linked instead of sensor tuning"
print(f"{environment}: SC202CS exposure/white-balance profile and lookup wrapper linked; no dummy tuning")
