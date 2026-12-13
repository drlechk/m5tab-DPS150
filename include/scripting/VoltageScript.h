#pragma once
#include "control/Protocol.h"
#include "scripting/Trigger.h"
#include <string_view>

namespace dps {
// Fixed-size plan. Parsing and file access never happen on the USB writer.
class VoltageScript {
 public:
  static constexpr size_t maxBytes = 1536, maxSteps = 32, maxOutputs = 6;
  struct Error {
    unsigned line = 0;
    const char* message = nullptr;
    explicit operator bool() const { return message != nullptr; }
  };
  static constexpr const char* shapes[] = {"sine", "triangle", "square", "rise", "fall", "steps"};
  unsigned size() const { return count; }
  uint32_t duration() const { return period; }
  unsigned repeats() const { return cycles; }  // zero means loop until Stop
  int minimum() const { return low; }
  int maximum() const { return high; }
  const Program& first() const { return steps[0].wave; }
  unsigned outputs() const { return outputCount; }
  const OutputRule& output(unsigned i) const { return rules[i]; }
  unsigned waits() const { return gateCount; }
  const Trigger& gate(unsigned i) const { return steps[i].gate; }
  uint32_t length(unsigned i) const { return steps[i].ms; }
  int endValue(unsigned i) const {
    const auto& w = steps[i].wave;
    return w.at(w.sweep() ? 1.f : 0.f);
  }
  bool adjustable() const { return !outputCount && !gateCount && count == 1 && first().mhz && cycles <= 1; }
  bool canRun(const State& s) const { return count && s.canRunRange(low, high); }
  bool done(uint64_t ms) const { return cycles && ms >= uint64_t(period) * cycles; }

  int preview(unsigned sample, unsigned intervals) const {
    if (sample == intervals) return endValue(count - 1);
    return voltage(uint64_t(period) * sample / intervals);
  }

  int voltage(uint64_t ms) const {
    if (!count) return 0;
    // Keep the original mHz phase across non-integral millisecond periods.
    if (!gateCount && count == 1 && first().mhz && !cycles) return first().voltage(ms % 1000000);
    uint32_t t = done(ms) ? period : ms % period;
    for (unsigned i = 0; i < count; ++i) {
      auto& step = steps[i];
      if (t < step.ms || i + 1 == count) {
        const auto& w = step.wave;
        if (w.mhz) return w.voltage(t);
        return w.at(float(t) / step.ms);
      }
      t -= step.ms;
    }
    return 0;
  }
  // Old API and quick controls compile to the same plan as a single script line.
  bool fromWave(Program wave) {
    if (wave.shape >= Shape::Count || wave.low < 0 || wave.high > 30000 || wave.low >= wave.high ||
        wave.low % 10 || wave.high % 10 || wave.mhz < 10 || wave.mhz > 500 || wave.mhz % 10)
      return false;
    count = period = gateCount = outputCount = 0;
    cycles = wave.single() ? 1 : 0;
    append(wave, periodMs(wave.mhz));
    return true;
  }

  Error compile(std::string_view source) {
    count = period = gateCount = outputCount = 0;
    cycles = 1;
    unsigned line = 0;
    auto fail = [&](const char* reason) {
      count = period = gateCount = outputCount = 0;
      return Error{line, reason};
    };
    if (source.size() > maxBytes || source.find('\0') != source.npos)
      return fail("Maximal 1536 Byte, keine Nullzeichen.");
    bool mode = false;
    Trigger gate;
    while (!source.empty()) {
      ++line;
      auto end = source.find('\n');
      auto row = source.substr(0, end);
      source.remove_prefix(end == source.npos ? source.size() : end + 1);
      row = row.substr(0, row.find('#'));
      auto op = token(row);
      if (op.empty()) continue;
      auto a = token(row), b = token(row), c = token(row);
      if (op == "wait" || op == "out") {
        if (a.size() && a.front() == 'G') a.remove_prefix(1);
        int pin = decimal(a, 1);
        if (!Trigger::supported(pin)) return fail("GPIO am Tab5 nicht freigegeben.");
        for (unsigned j = 0; j < outputCount; ++j)
          if (rules[j].pin == pin) return fail("GPIO bereits als Ausgang belegt.");
        if (op == "out") {
          if (count || gate.pin >= 0 || outputCount == maxOutputs)
            return fail("Maximal sechs Ausgänge vor dem ersten Abschnitt definieren.");
          auto& rule = rules[outputCount++];
          rule.pin = pin;
          if (b == "voltage")
            rule.metric = OutputRule::Voltage;
          else if (b == "current")
            rule.metric = OutputRule::Current;
          else if (b == "power")
            rule.metric = OutputRule::Power;
          else
            return fail("Messwert voltage, current oder power.");
          if (c != "<" && c != "<=" && c != ">" && c != ">=") return fail("Vergleich <, <=, > oder >=.");
          rule.above = c.front() == '>';
          rule.inclusive = c.size() == 2;
          rule.threshold = decimal(token(row), 1000);
          auto margin = token(row);
          rule.hysteresis = margin.empty() ? 0 : decimal(margin, 1000);
          int limit = rule.metric == OutputRule::Voltage   ? 30000
                      : rule.metric == OutputRule::Current ? 5000
                                                           : 150000;
          if (rule.threshold < 0 || rule.threshold > limit || rule.hysteresis < 0 ||
              rule.hysteresis > (rule.above ? rule.threshold : limit - rule.threshold) || !token(row).empty())
            return fail("Schwellwert und Hysterese in V, A oder W prüfen.");
          continue;
        }
        if (gate.pin >= 0) return fail("Zwischen zwei Triggern fehlt ein Abschnitt.");
        gate.pin = pin;
        unsigned event = 0;
        while (event <= Trigger::Low && b != Trigger::names[event]) ++event;
        if (event > Trigger::Low) return fail("Trigger rising, falling, change, high oder low.");
        gate.event = Trigger::Event(event);
        auto d = token(row), pull = token(row);
        int timeout = c.empty() ? 0 : decimal(c, 100);
        int debounce = d.empty() ? 20 : decimal(d, 1);
        if (timeout < 0 || timeout > 360000 || debounce < 0 || debounce > 1000 ||
            (timeout && timeout * 10 <= debounce))
          return fail("Timeout 0 bis 3600 s, länger als Entprellung (0 bis 1000 ms).");
        gate.timeout = timeout * 10;
        gate.debounce = debounce;
        if (pull == "up")
          gate.mode = PinMode::PullUp;
        else if (pull == "down")
          gate.mode = PinMode::PullDown;
        else if (!pull.empty() && pull != "float")
          return fail("Eingang up, down oder float.");
        if (!token(row).empty()) return fail("Zu viele Argumente.");
        continue;
      }
      if (!token(row).empty()) return fail("Zu viele Argumente.");
      if (op == "once" || op == "repeat") {
        if (mode || count || gate.pin >= 0 || !b.empty() || (op == "once" && !a.empty()))
          return fail("Einmal am Anfang once oder repeat angeben.");
        mode = true;
        if (op == "repeat") {
          cycles = 0;
          if (!a.empty()) {
            int n = decimal(a, 1);
            if (n < 1 || n > 999) return fail("Wiederholungen von 1 bis 999.");
            cycles = n;
          }
        }
        continue;
      }
      if (count == maxSteps) return fail("Maximal 32 Abschnitte.");
      unsigned shape = 0;
      while (shape < unsigned(Shape::Count) && op != shapes[shape]) ++shape;
      bool hold = op == "hold", ramp = op == "ramp";
      if (!hold && !ramp && shape == unsigned(Shape::Count)) return fail("Unbekannter Befehl.");
      int v = decimal(a, 100), u = hold ? v : decimal(b, 100);
      if (v < 0 || v > 3000 || u < 0 || u > 3000)
        return fail("Spannung 0 bis 30 V, maximal zwei Nachkommastellen.");
      int time = decimal(hold ? b : c, 100);
      if (hold || ramp) {
        if ((hold && !c.empty()) || time < 20 || time > 360000)
          return fail("Dauer 0.20 bis 3600 s. hold V s oder ramp V V s.");
        append(
            {10 * std::min(v, u), 10 * std::max(v, u), 0, v > u ? Shape::Fall : Shape::Rise, Playback::Once},
            time * 10);
      } else {
        if (v >= u) return fail("Minimum muss kleiner als Maximum sein.");
        if (time < 1 || time > 50) return fail("Frequenz 0.01 bis 0.50 Hz, Schritt 0.01.");
        append({10 * v, 10 * u, time * 10, Shape(shape), Playback::Once}, periodMs(time * 10));
      }
      if (gate.pin >= 0) {
        steps[count - 1].gate = gate;
        ++gateCount;
        gate = {};
      }
    }
    if (gate.pin >= 0) return fail("Nach wait fehlt ein Abschnitt.");
    if (!count) return fail("Mindestens einen Abschnitt angeben.");
    if (!cycles && count == 1) steps[0].wave.playback = Playback::Repeat;
    return {};
  }

 private:
  struct Step {
    Program wave;
    uint32_t ms;
    Trigger gate;
  };
  Step steps[maxSteps]{};
  unsigned count = 0, cycles = 1, gateCount = 0, outputCount = 0;
  OutputRule rules[maxOutputs]{};
  int low = 0, high = 0;
  uint32_t period = 0;
  static uint32_t periodMs(int mhz) { return (1000000 + mhz - 1) / mhz; }
  void append(Program wave, uint32_t ms) {
    low = count ? std::min(low, wave.low) : wave.low;
    high = count ? std::max(high, wave.high) : wave.high;
    steps[count++] = {wave, ms, {}};
    period += ms;
  }
  static std::string_view token(std::string_view& row) {
    constexpr auto space = " \t\r";
    row.remove_prefix(std::min(row.size(), row.find_first_not_of(space)));
    auto value = row.substr(0, row.find_first_of(space));
    row.remove_prefix(value.size());
    return value;
  }
  // Parse exact decimal hundredths or integers without rounding or locale rules.
  static int decimal(std::string_view s, int scale) {
    if (s.empty() || s.front() == '.' || s.back() == '.') return -1;
    int n = 0;
    bool fraction = false;
    for (char c : s) {
      if (c == '.' && !fraction && scale > 1) {
        fraction = true;
        continue;
      }
      if (c < '0' || c > '9' || n > 200000) return -1;
      if (fraction && !(scale /= 10)) return -1;
      n = n * 10 + c - '0';
    }
    return n * scale;
  }
};
}  // namespace dps
