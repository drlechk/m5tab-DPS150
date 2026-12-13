#pragma once
#include "scripting/VoltageScript.h"
#include <mutex>

namespace dps {
constexpr size_t History = 2048;
class Controller {
  std::mutex lock;
  State state{};
  Parser parser{};
  Sample* history = nullptr;
  uint32_t started = 0, lastTx = 0, lastDump = 0, rateStart = 0, baseSeq = 0, sentAt = 0;
  bool haveDump = false;
  bool updating = false;
  unsigned phase = 0;
  enum Pending { Idle, Queued, Sent, Verify } pending = Idle;
  Command command{};
  int confirmedV = 0, confirmedI = 0;
  enum Mode { Manual, Save, Recall, Wave } mode = Manual;
  Preset pair;
  uint8_t slot = 0;
  VoltageScript active;
  uint32_t waveTick = 0;
  uint64_t elapsed = 0;
  bool firstStep = false;
  PinAccess pinAccess = nullptr;
  TriggerWait wait;
  unsigned segment = 0;
  uint64_t boundary = 0;
  unsigned outputPins = 0;
  bool levels[VoltageScript::maxOutputs]{};
  bool updateOutputs() {
    for (unsigned i = 0; i < active.outputs(); ++i) {
      auto& rule = active.output(i);
      auto& live = state.live;
      int value = milli(rule.metric == OutputRule::Voltage   ? live.v
                        : rule.metric == OutputRule::Current ? live.i
                                                             : live.w);
      bool level = rule.level(value, levels[i]);
      if (i < outputPins && level == levels[i]) continue;
      outputPins = std::max(i + 1, outputPins);
      if (pinAccess(rule.pin, level ? PinMode::OutputHigh : PinMode::OutputLow) < 0) return false;
      levels[i] = level;
    }
    return true;
  }
  void releaseGpio() {
    while (outputPins) {
      auto i = --outputPins;
      pinAccess(active.output(i).pin, PinMode::DisableOutput);
      levels[i] = false;
    }
    releasePin();
  }
  void releasePin() {
    wait.release();
    state.waitingPin = -1;
  }
  void armTrigger(uint32_t now) {
    auto gate = active.gate(segment);
    if (gate.pin < 0) return;
    wait.arm(gate, pinAccess, now);
    state.waitingPin = gate.pin;
    state.message = de::waitTrigger;
  }
  // Hold the previous endpoint while waiting. The waveform clock excludes GPIO waits.
  int target(uint32_t now) {
    if (firstStep) {
      segment = elapsed = 0;
      boundary = active.length(0);
      firstStep = false;
      waveTick = now;
      armTrigger(now);
    }
    if (wait.active()) {
      if (wait.poll(now) != TriggerWait::Fired) return state.mv;
      releasePin();
      state.message = de::running;
      waveTick = now;
    }
    elapsed += uint32_t(now - waveTick);
    waveTick = now;
    while (active.waits() && elapsed >= boundary && !active.done(boundary)) {
      unsigned previous = segment;
      segment = (segment + 1) % active.size();
      armTrigger(now);
      if (wait.active()) elapsed = boundary;
      boundary += active.length(segment);
      if (wait.active()) return active.endValue(previous);
    }
    return active.voltage(elapsed);
  }
  bool allowed() const {
    if (mode == Save || mode == Recall) {
      if (state.output || !state.fits(pair)) return false;
      if (mode == Save) return true;
      return state.presets[slot] == pair && (!state.ovp || pair.mv <= state.ovp) &&
             (!state.ocp || pair.ma <= state.ocp);
    }
    if (mode == Wave) return active.canRun(state) && state.ma == confirmedI;
    return state.allows(command) && matches(command);
  }
  void advancePair() {
    // Apply current first, then voltage. Never retry a failed write.
    auto v = uint8_t(mode == Recall ? int(Voltage) : Memory1 + slot * 2);
    auto i = uint8_t(v + 1);
    if (state.value(i) != pair.ma)
      command = {i, pair.ma};
    else if (state.value(v) != pair.mv)
      command = {v, pair.mv};
    else
      return finish(mode == Save ? de::saved : de::applied);
    pending = Queued;
  }
  // The CDC callback can run after millis() is read by the writer but
  // before the writer acquires the mutex. A newer dump has age zero.
  uint32_t dumpAge(uint32_t now) const {
    uint32_t elapsed = now - lastDump;
    return elapsed > INT32_MAX ? 0 : elapsed;
  }
  bool matches(Command c) const {
    return c.reg != Output || !c.value || (confirmedV == state.mv && confirmedI == state.ma);
  }

  void finish(const char* msg) {
    releaseGpio();
    mode = Manual;
    state.running = false;
    state.message = msg;
    state.busy = false;
    pending = Idle;
  }
  void receive(uint8_t reg, const uint8_t* p, size_t n, uint32_t now) {
    ++state.frames;
    if (!decode(state, reg, p, n, now)) {
      if (reg == All) ++state.badDumps;
      return;
    }
    if (reg == Live || reg == All) history[(state.seq - 1) % History] = state.live;
    if (reg == All) {
      haveDump = true;
      lastDump = now;
      // Only a new GET after the write may confirm it. Do not retry writes.
      if (pending == Verify && state.value(command.reg) == command.value) {
        if (mode == Wave) {
          pending = Idle;
          confirmedV = state.mv;
        } else if (mode == Save || mode == Recall) {
          if (!allowed())
            finish(de::aborted);
          else if (command.reg == Current || (command.reg >= Memory1 && (command.reg - Memory1) % 2))
            advancePair();
          else if (state.value(command.reg + 1) != pair.ma)
            finish(de::checkCurrent);
          else
            finish(mode == Save ? de::saved : de::applied);
        } else
          finish("");
      }
    }
    state.online = state.identified() && haveDump && dumpAge(now) < 1200;
    if (mode == Wave && (!allowed() || (pending == Idle && state.mv != confirmedV))) finish(de::stateChange);
  }

 public:
  void maintenance(bool value) {
    std::lock_guard guard(lock);
    updating = value;
  }
  bool reserveRestart() {
    std::lock_guard guard(lock);
    if (updating || state.busy || (state.attached && state.output)) return false;
    updating = true;
    return true;
  }
  void init(Sample* buffer, PinAccess reader = nullptr) {
    history = buffer;
    pinAccess = reader;
  }
  void setUsb(UsbStatus status) {
    std::lock_guard guard(lock);
    state.usb = status;
  }
  void connect(uint32_t now) {
    std::lock_guard guard(lock);
    if (state.paused) return;
    auto id = state.session + 1;
    const auto usb = state.usb;
    releaseGpio();
    state = {};
    state.usb = usb;
    state.session = id;
    state.attached = true;
    started = rateStart = lastTx = now;
    baseSeq = phase = 0;
    haveDump = false;
    mode = Manual;
    pending = Idle;
    parser = {};
  }
  void disconnect(const char* reason) {
    std::lock_guard guard(lock);
    state.bridge = Bridge::Local;
    state.attached = state.online = false;
    finish(reason);
  }
  void pause(bool paused) {
    std::lock_guard guard(lock);
    if (state.pcControl()) return;
    state.paused = paused;
    if (paused) {
      state.online = false;
      finish(de::released);
    }
  }
  bool setBridge(bool on, uint32_t session) {
    std::lock_guard guard(lock);
    if (session != state.session) return false;
    if (on) {
      if (updating || state.busy || !state.online || !state.attached || !state.identified()) return false;
      state.busy = true;
      state.message = de::switching;
      state.bridge = Bridge::Starting;
    } else {
      if (state.bridge != Bridge::Ready) return false;
      state.bridge = Bridge::Stopping;
      state.message = de::switching;
    }
    return true;
  }
  void bridgeReady() {
    std::lock_guard guard(lock);
    if (state.bridge != Bridge::Starting) return;
    state.message = de::pcControl;
    state.bridge = Bridge::Ready;
  }
  void feed(const uint8_t* data, size_t n, uint32_t now) {
    std::lock_guard guard(lock);
    if (!state.attached || state.paused) return;
    state.received += n;
    parser.feed(data, n, [&](auto reg, auto p, auto len) { receive(reg, p, len, now); });
    state.errors = parser.errors;
  }
  bool memory(uint32_t session, int index, Preset values, bool save) {
    std::lock_guard guard(lock);
    if (updating || session != state.session || state.busy || index < 0 || index >= 6) return false;
    slot = index;
    pair = values;
    mode = save ? Save : Recall;
    if (!allowed()) {
      mode = Manual;
      return false;
    }
    state.busy = true;
    state.message = de::pending;
    advancePair();
    return true;
  }
  bool startProgram(uint32_t session, Program wave) {
    VoltageScript script;
    return script.fromWave(wave) && startScript(session, script);
  }
  bool startScript(uint32_t session, const VoltageScript& script) {
    std::lock_guard guard(lock);
    if (updating || session != state.session || state.busy || !script.canRun(state)) return false;
    if ((script.waits() || script.outputs()) && !pinAccess) return false;
    active = script;
    state.running = state.busy = firstStep = true;
    state.program = active.first();
    confirmedV = state.mv;
    confirmedI = state.ma;
    mode = Wave;
    state.message = de::running;
    return true;
  }
  bool stopProgram(uint32_t session) {
    std::lock_guard guard(lock);
    if (session != state.session || mode != Wave) return false;
    finish(de::stopped);
    return true;
  }
  bool submit(Command c, uint32_t session, int mv = -1, int ma = -1) {
    std::lock_guard guard(lock);
    if (session != state.session || !state.allows(c)) return false;
    if ((state.busy || updating) && !(c.reg == Output && !c.value)) return false;
    confirmedV = mv;
    confirmedI = ma;
    if (!matches(c)) return false;
    releaseGpio();
    mode = Manual;
    state.running = false;
    command = c;
    pending = Queued;
    state.busy = true;
    state.message = de::pending;
    return true;
  }
  // One writer, spaced at least 50 ms apart. A full status includes the same
  // V/I/P triple as C3 and also detects front-panel and protection changes.
  Packet next(uint32_t now) {
    std::lock_guard guard(lock);
    if (!state.attached || state.paused) return {};
    if (haveDump && dumpAge(now) >= 1200) state.online = false;
    if (now - rateStart >= 1000) {
      state.hz = 1000.f * (state.seq - baseSeq) / (now - rateStart);
      rateStart = now;
      baseSeq = state.seq;
    }
    if (state.pcControl()) {
      if (state.bridge == Bridge::Ready) {
        const auto age = int32_t(now - state.live.ms);
        state.message = state.online ? de::pcControl : age < 1200 ? de::pcPartial : de::pcLast;
      }
      return {};
    }
    if (mode == Wave && active.outputs()) {
      if (!allowed() || dumpAge(now) > 350)
        finish(de::programError);
      else if (!updateOutputs())
        finish(de::gpioError);
    }
    // Sample on each writer iteration (~2 ms), independently of the 50 ms USB pacing.
    if (wait.active()) {
      const auto result = wait.poll(now);
      if (result == TriggerWait::Timeout)
        finish(de::triggerTimeout);
      else if (result == TriggerWait::Error)
        finish(de::gpioError);
    }
    // Older DPS firmware can drop queries during session startup. Keep
    // receiving unsolicited frames while waiting, then resume 50 ms polling.
    if (now - lastTx < (phase == 1 || phase == 2 ? 500u : 50u)) return {};
    lastTx = now;
    if (mode == Wave) {
      if (!allowed() || dumpAge(now) > 350) {
        finish(de::programError);
      } else if (pending == Idle) {
        int mv = target(now);
        if (mv != state.mv) {
          command = {Voltage, mv};
          pending = Queued;
        } else if (active.done(elapsed))
          finish(de::complete);
      }
    }
    if (pending == Queued) {
      if (allowed()) {
        pending = Sent;
        sentAt = now;
        return write(command);
      }
      finish(de::noLongerValid);
    }
    if (pending == Sent) pending = Verify;
    if (pending == Verify && now - sentAt >= 900) finish(mode == Manual ? de::notConfirmed : de::checkDevice);
    if (phase < 5) {
      switch (phase++) {
        case 0:
          return encode(0xc1, 0, 1);
        case 1:
          return encode(0xb0, 0, 5);
        case 2:
          return read(Model);
        case 3:
          return read(Hardware);
        case 4:
          return read(Firmware);
      }
    }
    if (!state.identified() && phase++ % 10 == 0) return read(Model);
    return read(All);
  }
  bool expired(uint32_t now) {
    std::lock_guard guard(lock);
    return !state.pcControl() && now - started > 3500 &&
           (!state.identified() || !haveDump || dumpAge(now) > 2500);
  }
  State snapshot() {
    std::lock_guard guard(lock);
    return state;
  }
  // The caller supplies storage so neither USB callbacks nor drawing allocate.
  size_t copy(Sample* dest, size_t capacity, uint32_t since, State& s) {
    std::lock_guard guard(lock);
    s = state;
    size_t count = std::min({capacity, History, size_t(s.seq), size_t(s.seq - since)});
    size_t pos = (s.seq - count) % History;
    size_t first = std::min(count, History - pos);
    if (count) {
      memcpy(dest, history + pos, first * sizeof(Sample));
      memcpy(dest + first, history, (count - first) * sizeof(Sample));
    }
    return count;
  }
};
extern Controller device;
}  // namespace dps
