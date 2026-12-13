#pragma once
#include "hardware/WifiQrScanner.h"
namespace dps::wifiqr {
inline State testState = State::Idle;
inline Credentials testCredentials;
inline unsigned testStarts = 0, testStops = 0;
bool start() {
  ++testStarts;
  testState = State::Scanning;
  return true;
}
void stop() {
  ++testStops;
  testState = State::Idle;
}
State state() { return testState; }
Diagnostic diagnostic() { return {"test capture", 5}; }
bool takeResult(Credentials& out) {
  if (testState != State::Found) return false;
  out = testCredentials;
  testState = State::Idle;
  return true;
}
bool copyPreview(uint16_t* dest, size_t pixels, uint32_t& revision) {
  if (!dest || pixels < previewWidth * previewHeight || revision) return false;
  // Test-only placeholder, not a purported photo from hardware.
  for (unsigned y = 0; y < previewHeight; ++y)
    for (unsigned x = 0; x < previewWidth; ++x)
      dest[y * previewWidth + x] = ((x / 32 + y / 32) % 2) ? 0x4208 : 0x2104;
  revision = 1;
  return true;
}
}  // namespace dps::wifiqr
