Import("env")

ESP32P4_ASM_ABI_FLAGS = [
    "-march=rv32imafc_zicsr_zifencei_xesppie",
    "-mabi=ilp32f",
]

env.Append(
    ASFLAGS=ESP32P4_ASM_ABI_FLAGS,
    ASPPFLAGS=ESP32P4_ASM_ABI_FLAGS,
)
