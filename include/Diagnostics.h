#pragma once
#include <Arduino.h>
#include <mutex>

namespace dps {
// Only the USB writer changes ownership. Finish any in-flight diagnostic
// before draining the CDC queues and handing the port to the PC.
class Diagnostics {
  std::mutex lock;
  bool quiet = false;

 public:
  void mute(bool value) {
    std::lock_guard guard(lock);
    quiet = value;
    // Arduino HWCDC with a zero TX timeout discards one contiguous
    // ring-buffer region per flush. A wrapped queue has two regions.
    Serial.flush();
    Serial.flush();
  }
  template <typename... Args>
  void printf(const char* fmt, Args... args) {
    std::lock_guard guard(lock);
    if (!quiet && Serial) Serial.printf(fmt, args...);
  }
  void println(const char* line) { printf("%s\n", line); }
};
inline Diagnostics diagnostics;
}  // namespace dps
