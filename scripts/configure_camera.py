"""Use the Tab5 camera and its ISP profile, including with existing sdkconfigs."""
from pathlib import Path
import re

def configure(text):
    choices = {
        # On-demand Tab5 QR scanner. M5Stack's demo uses the SC202CS driver
        # for the sensor marketed as SC2356. Enable AE/AGC for indoor scanning.
        "CONFIG_CAMERA_SC202CS": True,
        "CONFIG_CAMERA_SC202CS_AUTO_DETECT_MIPI_INTERFACE_SENSOR": True,
        "CONFIG_CAMERA_SC202CS_MIPI_RAW8_1280X720_30FPS": True,
        "CONFIG_CAMERA_SC202CS_MIPI_DEFAULT_FMT_RAW8_1280X720_30FPS": True,
        "CONFIG_ESP_VIDEO_ENABLE_MIPI_CSI_VIDEO_DEVICE": True,
        "CONFIG_ESP_VIDEO_ENABLE_ISP_VIDEO_DEVICE": True,
        "CONFIG_ESP_VIDEO_ENABLE_ISP_PIPELINE_CONTROLLER": True,
        # DW-GDMA is already cache-safe (display/PPA). CSI must keep its
        # callback context in internal RAM too; default malloc may use PSRAM.
        "CONFIG_CAM_CTLR_MIPI_CSI_ISR_CACHE_SAFE": True,
        "CONFIG_ESP_VIDEO_ENABLE_DVP_VIDEO_DEVICE": False,
        "CONFIG_ESP_VIDEO_ENABLE_SPI_VIDEO_DEVICE": False,
        "CONFIG_ESP_VIDEO_ENABLE_USB_UVC_VIDEO_DEVICE": False,
        "CONFIG_ESP_VIDEO_ENABLE_HW_H264_VIDEO_DEVICE": False,
        "CONFIG_ESP_VIDEO_ENABLE_HW_JPEG_ENC_VIDEO_DEVICE": False,
        "CONFIG_ESP_VIDEO_ENABLE_HW_JPEG_DEC_VIDEO_DEVICE": False,
    }
    # The Arduino baseline can carry enabled drivers for many unrelated
    # cameras. Never probe their addresses on the Tab5's shared audio/touch bus.
    other_sensors = (
        "BF20A6 BF3031 BF3045 BF3901 BF3925 BF3A03 GC0308 GC032A GC2053 GC2145 "
        "GC2607 GC4053 JXH63P LT6911 MIRA220 MIT245 MT9D111 OS02N10 OS04C10 "
        "OV2640 OV2710 OV3640 OV3660 OV5640 OV5645 OV5647 OV9281 SC030IOT "
        "SC035HGS SC101IOT SC121AT SC132GS SC1346 SC2331 SC2336 SC2337P "
        "STI2250 ARDUCAM_IMX500 PIVARIETY TC358743"
    ).split()
    choices.update({f"CONFIG_CAMERA_{sensor}": False for sensor in other_sensors})
    for key, value in choices.items():
        pattern = rf"^(?:{key}=.*|# {key} is not set)$"
        setting = (f"{key}=y" if value else f"# {key} is not set") if isinstance(value, bool) else f"{key}={value}"
        if re.search(pattern, text, flags=re.M):
            text = re.sub(pattern, setting, text, flags=re.M)
        else:
            text = text.rstrip() + "\n" + setting + "\n"
    return text


if "Import" in globals():
    Import("env")
    root = Path(env.subst("$PROJECT_DIR"))
    name = env.subst("$PIOENV")
    path = root / f"sdkconfig.{name}"
    original = path.read_text() if path.exists() else (root / "sdkconfig.defaults").read_text()
    updated = configure(original)
    if updated != original or not path.exists():
        path.write_text(updated)
