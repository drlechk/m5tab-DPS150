#pragma once
#include "control/UsbStatus.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace dps {
enum Register : uint8_t {
  Input = 0xc0,
  Voltage = 0xc1,
  Current = 0xc2,
  Live = 0xc3,
  Temperature = 0xc4,
  Memory1 = 0xc5,  // six consecutive voltage/current pairs through 0xd0
  Ovp = 0xd1,
  Ocp = 0xd2,
  Capacity = 0xd9,
  Energy = 0xda,
  Output = 0xdb,
  Protection = 0xdc,
  Mode = 0xdd,
  Model = 0xde,
  Hardware = 0xdf,
  Firmware = 0xe0,
  MaxV = 0xe2,
  MaxI = 0xe3,
  All = 0xff
};

struct Packet {
  uint8_t bytes[9]{};
  size_t size = 0;
};
inline uint8_t checksum(const uint8_t* p, size_t n) {
  uint8_t sum = 0;
  while (n--) sum += *p++;
  return sum;
}
inline Packet encode(uint8_t cmd, uint8_t reg, uint8_t value) {
  return {{0xf1, cmd, reg, 1, value, uint8_t(reg + 1 + value)}, 6};
}
inline Packet read(uint8_t reg) { return encode(0xa1, reg, 0); }
// User commands are in mV or mA (0/1 for output).
struct Command {
  uint8_t reg;
  int value;
};
inline Packet write(Command c) {
  if (c.reg == Output) return encode(0xb1, Output, c.value);
  Packet p{{0xf1, 0xb1, c.reg, 4}, 9};
  float f = c.value / 1000.f;
  static_assert(sizeof(float) == 4 && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__);
  memcpy(p.bytes + 4, &f, 4);
  p.bytes[8] = checksum(p.bytes + 2, 6);
  return p;
}

// CDC chunks may split any frame, including at the checksum. After a corrupt
// frame scan its contents again so the next valid header is never discarded.
class Parser {
  uint8_t buffer[260]{};
  size_t used = 0;

 public:
  uint32_t errors = 0;
  template <class Sink>
  void feed(const uint8_t* data, size_t n, Sink receive) {
    while (n--) {
      buffer[used++] = *data++;
      while (used) {
        size_t discard = 1;
        if (buffer[0] == 0xf0) {
          if (used < 2) break;
          if (buffer[1] == 0xa1 || buffer[1] == 0xb1) {
            if (used < 4) break;
            const size_t size = 5 + buffer[3];
            if (used < size) break;
            if (buffer[size - 1] == checksum(buffer + 2, size - 3)) {
              receive(buffer[2], buffer + 4, buffer[3]);
              discard = size;
            } else
              ++errors;
          }
        }
        used -= discard;
        if (used) memmove(buffer, buffer + discard, used);
      }
    }
  }
};
struct Sample {
  uint32_t ms;
  float v, i, w;
};
struct Preset {
  int mv = -1, ma = -1;
  bool operator==(Preset other) const { return mv == other.mv && ma == other.ma; }
};
enum class Shape : uint8_t { Sine, Triangle, Square, Rise, Fall, Steps, Count };
enum class Playback : uint8_t { Default, Once, Repeat };
struct Program {
  int low = 0, high = 0, mhz = 0;  // mV and millihertz
  Shape shape = Shape::Sine;
  Playback playback = Playback::Default;
  bool sweep() const { return shape >= Shape::Rise; }
  bool single() const { return playback == Playback::Default ? sweep() : playback == Playback::Once; }
  bool done(uint32_t elapsed) const { return single() && uint64_t(elapsed) * mhz >= 1000000; }
  float fraction(float t) const {
    switch (shape) {
      case Shape::Sine:
        return (1.f - std::cos(t * 6.28318530718f)) * .5f;
      case Shape::Triangle:
        return 1.f - std::abs(2.f * t - 1.f);
      case Shape::Square:
        return t < .5f ? 0.f : 1.f;
      case Shape::Rise:
        return t;
      case Shape::Fall:
        return 1.f - t;
      case Shape::Steps:
        // A repeating staircase must include its high plateau before wrap.
        return std::min(1.f, std::floor(t * (single() ? 10.f : 11.f)) / 10.f);
      default:
        return 0.f;
    }
  }
  int at(float t) const { return low + 10 * int(std::lround((high - low) * fraction(t) / 10.f)); }
  int voltage(uint32_t elapsed) const {
    const float t = done(elapsed) ? (sweep() ? 1.f : 0.f) : (uint64_t(elapsed) * mhz % 1000000) / 1000000.f;
    return at(t);
  }
};
enum class Bridge { Local, Starting, Ready, Stopping };
struct State {
  Bridge bridge = Bridge::Local;
  bool pcControl() const { return bridge != Bridge::Local; }
  bool showValues() const { return online || (pcControl() && attached && seq); }
  UsbStatus usb{};
  Preset presets[6]{};
  Program program{};
  bool running = false;
  int waitingPin = -1;
  uint32_t received = 0, frames = 0, badDumps = 0;
  const char* usbLabel() const { return pcControl() ? "USB-C / PC" : paused ? de::paused : usb.label(); }
  const char* connection() const {
    if (bridge == Bridge::Ready) return de::emulation;
    if (pcControl()) return de::switching;
    if (paused) return de::released;
    if (online) return "DPS online";
    switch (usb.stage) {
      case UsbStage::Starting:
        return de::hostStart;
      case UsbStage::Waiting:
        return usb.power ? de::noDevice : de::noPower;
      case UsbStage::HostError:
        return de::noHost;
      case UsbStage::Other:
        return de::otherDevice;
      case UsbStage::Opening:
        return de::deviceFound;
      case UsbStage::OpenError:
        return de::noPort;
      case UsbStage::TransferError:
        return de::transferError;
      case UsbStage::Connected:
        if (!attached) return de::noResponse;
        if (!received) return de::waitResponse;
        if (!frames) return de::noFrames;
        if (model[0] && !identified()) return de::unknownModel;
        if (!identified()) return de::waitModel;
        return badDumps ? de::badDump : de::waitDump;
    }
    return "";
  }
  char model[24]{}, hardware[24]{}, firmware[24]{};
  float input = 0, temp = 0, ah = 0, wh = 0, hz = 0;
  Sample live{};
  int mv = 0, ma = 0, ovp = 0, ocp = 0, maxV = 0, maxI = 0;
  uint8_t protection = 0, mode = 0;
  bool output = false, online = false, attached = false, paused = false, busy = false;
  uint32_t session = 0, seq = 0, errors = 0;
  const char* message = "";
  bool identified() const {
    return !strcmp(model, "DPS-150") || !strcmp(model, "DPS150") || !strcmp(model, "DPS-150P") ||
           !strcmp(model, "DPS150P") || !strcmp(model, "DPS150PD") || !strcmp(model, "DPS-150PD");
  }
  int value(uint8_t reg) const {
    if (reg >= Memory1 && reg < Memory1 + 12) {
      auto p = presets[(reg - Memory1) / 2];
      return (reg - Memory1) % 2 ? p.ma : p.mv;
    }
    switch (reg) {
      case Voltage:
        return mv;
      case Current:
        return ma;
      case Ovp:
        return ovp;
      case Ocp:
        return ocp;
      case Output:
        return output;
      default:
        return -1;
    }
  }
  const char* fault() const {
    static const char* const codes[] = {"OK", "OVP", "OCP", "OPP", "OTP", "LVP", "REP"};
    return protection < 7 ? codes[protection] : de::error;
  }
  int limit(uint8_t reg) const {
    switch (reg) {
      case Voltage:
        return std::min(maxV, 30000) / 10 * 10;
      case Current:
        return std::min(maxI, 5000);
      case Ovp:
        return 30000;
      case Ocp:
        return 5100;
      default:
        return 1;
    }
  }
  bool fits(Preset p) const { return allows({Voltage, p.mv}) && allows({Current, p.ma}); }
  bool canRunRange(int low, int high) const {
    return output && !protection && ma > 0 && (!ocp || ma <= ocp) && allows({Voltage, low}) &&
           fits({high, ma}) && (!ovp || high <= ovp);
  }
  bool canRun(Program wave) const {
    return wave.shape < Shape::Count && wave.low < wave.high && canRunRange(wave.low, wave.high) &&
           wave.mhz >= 10 && wave.mhz <= 500 && wave.mhz % 10 == 0;
  }
  bool allows(Command c) const {
    if (!attached || !identified() || paused || pcControl()) return false;
    if (c.reg == Output && c.value == 0) return true;
    if (!online || c.value < 0 || c.value > limit(c.reg)) return false;
    switch (c.reg) {
      case Voltage:
        return c.value % 10 == 0 && maxV > 0;
      case Current:
        return maxI > 0;
      case Ovp:
        return c.value > 0 && c.value % 10 == 0;
      case Ocp:
        return c.value > 0;
      case Output:
        return !protection && maxV > 0 && maxI > 0 && mv <= limit(Voltage) && ma <= limit(Current) &&
               (!ovp || mv <= ovp) && (!ocp || ma <= ocp);
      default:
        return false;
    }
  }
};
inline float number(const uint8_t* p) {
  float f;
  memcpy(&f, p, 4);
  return f;
}
inline bool valid(float x, float low, float high) { return x >= low && x <= high; }
inline int milli(float x) { return int(std::lround(x * 1000.f)); }
inline int ceilingMilli(float x) { return int(std::floor(x * 1000.f + 0.001f)); }

// Decode into a copy. Invalid or truncated dumps must never partially update
// the limits, output switch or setpoints used to authorize the next write.
inline bool decode(State& state, uint8_t reg, const uint8_t* p, size_t n, uint32_t now) {
  State s = state;
  if (reg >= Model && reg <= Firmware) {
    if (!n || n >= sizeof(s.model)) return false;
    auto* out = reg == Model ? s.model : reg == Hardware ? s.hardware : s.firmware;
    while (n && (!p[n - 1] || p[n - 1] == ' ' || p[n - 1] == '\r' || p[n - 1] == '\n')) --n;
    while (n && *p == ' ') {
      ++p;
      --n;
    }
    for (size_t j = 0; j < n; ++j) out[j] = p[j] >= 32 && p[j] < 127 ? char(p[j]) : '?';
    out[n] = 0;
  } else if (reg == All || reg == Live) {
    if (reg == All) {
      if (n < 110 || p[107] > 1 || p[109] > 1) return false;
      s.input = number(p);
      s.temp = number(p + 24);
      s.ah = number(p + 99);
      s.wh = number(p + 103);
      if (!valid(s.input, 0, 60) || !valid(s.temp, -60, 200) || !valid(s.ah, 0, 1e8f) ||
          !valid(s.wh, 0, 1e9f) || !valid(number(p + 4), 0, 31) || !valid(number(p + 8), 0, 6) ||
          !valid(number(p + 76), 0, 40) || !valid(number(p + 80), 0, 10))
        return false;
      s.mv = milli(number(p + 4));
      s.ma = milli(number(p + 8));
      for (int j = 0; j < 6; ++j) {
        float v = number(p + 28 + j * 8), a = number(p + 32 + j * 8);
        // A bad memory cell must not suppress live data or become a zero preset.
        s.presets[j] = valid(v, 0, 30) && valid(a, 0, 5) ? Preset{milli(v), milli(a)} : Preset{};
      }
      s.ovp = milli(number(p + 76));
      s.ocp = milli(number(p + 80));
      s.output = p[107];
      s.protection = p[108];
      s.mode = p[109];
      if (n >= 119) {
        if (!valid(number(p + 111), 0, 40) || !valid(number(p + 115), 0, 10)) return false;
        s.maxV = ceilingMilli(number(p + 111));
        s.maxI = ceilingMilli(number(p + 115));
      }
      p += 12;
    } else if (n != 12)
      return false;
    s.live = {now, number(p), number(p + 4), number(p + 8)};
    if (!valid(s.live.v, -1, 50) || !valid(s.live.i, -1, 10) || !valid(s.live.w, -10, 300)) return false;
    ++s.seq;
  } else if (reg == Output || reg == Mode || reg == Protection) {
    if (n != 1 || (reg != Protection && *p > 1)) return false;
    if (reg == Output) s.output = *p;
    if (reg == Mode) s.mode = *p;
    if (reg == Protection) s.protection = *p;
  } else {
    if (n != 4) return false;
    const float f = number(p);
    if (!std::isfinite(f)) return false;
    if (reg == Input && valid(f, 0, 60))
      s.input = f;
    else if (reg == Temperature && valid(f, -60, 200))
      s.temp = f;
    else if (reg == MaxV && valid(f, 0, 40))
      s.maxV = ceilingMilli(f);
    else if (reg == MaxI && valid(f, 0, 10))
      s.maxI = ceilingMilli(f);
    else if (reg == Capacity && valid(f, 0, 1e8f))
      s.ah = f;
    else if (reg == Energy && valid(f, 0, 1e9f))
      s.wh = f;
    else if (reg == Voltage && valid(f, 0, 31))
      s.mv = milli(f);
    else if (reg == Current && valid(f, 0, 6))
      s.ma = milli(f);
    else
      return false;
  }
  state = s;
  return true;
}
}  // namespace dps
