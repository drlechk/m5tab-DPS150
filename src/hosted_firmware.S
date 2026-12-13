    .section .rodata.hosted_firmware, "a", @progbits
    .balign 4
    .global hosted_firmware_start
    .global hosted_firmware_end
hosted_firmware_start:
    .incbin "assets/esp32c6-v3.0.7.bin"
hosted_firmware_end:
    .balign 4
