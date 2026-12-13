#pragma once
#include <cstdint>
#include <initializer_list>

namespace dps {
enum class PinMode { Sample, Floating, PullUp, PullDown, Release, OutputLow, OutputHigh, DisableOutput };
using PinAccess = int (*)(int, PinMode);
struct Trigger {
  enum Event { Rising, Falling, Change, High, Low };
  static constexpr const char* names[] = {"rising", "falling", "change", "high", "low"};
  static bool supported(int pin) {
    // Tab5 PORT.A, EXT and general purpose M5-Bus pins. Exclude boot and internal buses.
    for (int p : {53, 54, 0, 1, 49, 50, 2, 3, 4, 16, 45, 47, 48, 51})
      if (p == pin) return true;
    return false;
  }
  int8_t pin = -1;
  Event event = Rising;
  uint32_t timeout = 0, debounce = 20;
  PinMode mode = PinMode::Floating;
};

struct OutputRule {
  enum Metric { Voltage, Current, Power };
  int pin = -1;
  Metric metric = Voltage;
  bool above = false, inclusive = false;
  int threshold = 0, hysteresis = 0;  // milli-units
  bool level(int value, bool on) const {
    int delta = above ? value - threshold : threshold - value;
    if (on && hysteresis) return delta > -hysteresis;
    return inclusive ? delta >= 0 : delta > 0;
  }
};

class TriggerWait {
 public:
  enum Result { Waiting, Fired, Timeout, Error };
  bool active() const { return spec.pin >= 0; }
  int pin() const { return spec.pin; }
  void release() {
    if (active() && io) io(spec.pin, PinMode::Release);
    spec.pin = -1;
  }
  void arm(Trigger trigger, PinAccess reader, uint32_t now) {
    spec = trigger;
    io = reader;
    since = changed = now;
    candidate = stable = io ? io(spec.pin, spec.mode) : -1;
    fired = false;
  }
  Result poll(uint32_t now) {
    if (fired) return Fired;
    if (stable < 0) return Error;
    if (spec.timeout && now - since >= spec.timeout) return Timeout;
    int sample = io(spec.pin, PinMode::Sample);
    if (sample < 0) return Error;
    if (candidate != sample) {
      candidate = sample;
      changed = now;
    }
    if (now - changed < spec.debounce) return Waiting;
    bool edge = stable != candidate;
    stable = candidate;
    switch (spec.event) {
      case Trigger::Rising:
        fired = edge && stable;
        break;
      case Trigger::Falling:
        fired = edge && !stable;
        break;
      case Trigger::Change:
        fired = edge;
        break;
      case Trigger::High:
        fired = stable;
        break;
      case Trigger::Low:
        fired = !stable;
        break;
    }
    return fired ? Fired : Waiting;
  }

 private:
  PinAccess io = nullptr;
  Trigger spec;
  uint32_t since = 0, changed = 0;
  int candidate = 0, stable = 0;
  bool fired = false;
};
}  // namespace dps
