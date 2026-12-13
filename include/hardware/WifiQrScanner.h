#pragma once
#include "hardware/WifiQr.h"

namespace dps::wifiqr {
constexpr unsigned previewWidth = 600, previewHeight = 600;
enum class State {
  Idle,
  Starting,
  Scanning,
  NotWifi,
  Invalid,
  Unsupported,
  Found,
  CameraError,
  TimedOut,
  Stopping
};
// UI-thread API. Camera/decoder run on a separate, on-demand worker.
bool start();
void stop();
State state();
// Static stage name and error code, retained until the next scan.
struct Diagnostic {
  const char* stage = "";
  int code = 0;
};
Diagnostic diagnostic();
bool takeResult(Credentials& out);
// Copy under a short mutex; never hand LVGL a live camera/decoder buffer.
bool copyPreview(uint16_t* destination, size_t pixels, uint32_t& revision);
}  // namespace dps::wifiqr
