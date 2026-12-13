#pragma once
#include "ui/Language.h"
#include <cstdint>

namespace dps {
enum class UsbStage { Starting, HostError, Waiting, Other, Opening, OpenError, Connected, TransferError };
struct UsbStatus {
  UsbStage stage = UsbStage::Starting;
  uint16_t vid = 0, pid = 0;
  uint8_t address = 0, interface = 0;
  int error = 0;
  bool power = false;
  const char* label() const {
    switch (stage) {
      case UsbStage::Starting:
        return de::starting;
      case UsbStage::HostError:
        return de::usbError;
      case UsbStage::Waiting:
        return power ? de::unplugged : de::usbPower;
      case UsbStage::Other:
        return de::detected;
      case UsbStage::Opening:
        return de::opening;
      case UsbStage::OpenError:
        return de::cdcError;
      case UsbStage::Connected:
        return de::connected;
      case UsbStage::TransferError:
        return de::dataError;
    }
    return "USB";
  }
  bool candidate() const { return vid == 0x2e3c && pid == 0x5740; }
  bool failed() const {
    return stage == UsbStage::HostError || stage == UsbStage::OpenError || stage == UsbStage::TransferError ||
           (stage == UsbStage::Waiting && !power);
  }
};

// M5Unified 0.3.0 leaves P3 of the Tab5's PI4IOE at 0x44 as an input.
// Latch high before enabling the output. Only touch USB5V_EN and verify
// configuration by reading back IO_DIR, OUT_SET and OUT_H_IM.
template <class Expander>
bool enableUsbPower(Expander& io) {
  constexpr uint8_t bit = 1 << 3;
  uint8_t direction = 0, level = 0, highZ = 0;
  return io.digitalWrite(3, true) && io.setHighImpedance(3, false) && io.setDirection(3, true) &&
         io.readRegister(0x03, &direction, 1) && io.readRegister(0x05, &level, 1) &&
         io.readRegister(0x07, &highZ, 1) && (direction & level & bit) && !(highZ & bit);
}
}  // namespace dps
