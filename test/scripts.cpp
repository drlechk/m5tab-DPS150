#include <stdlib.h>
#include <unistd.h>
#include "web/ScriptApi.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

using namespace dps;
namespace {
int pin[55]{};
PinMode mode[55]{};
int gpio(int p, PinMode action) {
  assert(Trigger::supported(p));
  if (action != PinMode::Sample) mode[p] = action;
  if (action == PinMode::OutputHigh) pin[p] = 1;
  if (action == PinMode::DisableOutput || action == PinMode::OutputLow) pin[p] = 0;
  return pin[p];
}
std::vector<uint8_t> data;
Sample history[History];
Controller controller;
void dump(uint32_t now) {
  data[143] = checksum(data.data() + 2, 141);
  controller.feed(data.data(), data.size(), now);
}
void setup() {
  std::ifstream in("test/capture.bin", std::ios::binary);
  data.assign(std::istreambuf_iterator<char>(in), {});
  assert(data.size() >= 144);
  controller.init(history, gpio);
  controller.connect(0);
  for (auto t : {50, 550, 1050, 1100, 1150, 1200}) controller.next(t);
  dump(1205);
  data.resize(144);
  assert(controller.snapshot().output);
}
void language() {
  VoltageScript plan;
  for (unsigned j = 0; j < 6; ++j) {
    auto entry = scripts.get(j);
    assert(!plan.compile(entry.source));
    Program wave{0, 1000, 100, Shape(j)};
    assert(plan.adjustable() && plan.first().single() == wave.single());
    for (unsigned t = 0; t <= 20200; t += 50) assert(plan.voltage(t) == wave.voltage(t));
  }
  assert(!plan.compile("# setup\r\nrepeat 2\nhold 1.50 1 # pause\nramp 1.50 3 2\nramp 3 0 2"));
  assert(plan.minimum() == 0 && plan.maximum() == 3000 && plan.duration() == 5000);
  assert(plan.voltage(0) == 1500 && plan.voltage(2000) == 2250 && plan.voltage(4000) == 1500);
  assert(plan.preview(160, 160) == 0);
  assert(plan.voltage(5000) == 1500 && !plan.done(9999) && plan.done(10000) && !plan.voltage(10000));
  assert(plan.compile("once\n# header\nhold 1.123 3").line == 3);
  for (auto bad : {"",
                   "#",
                   "repeat 0\nhold 1 1",
                   "once\nonce\nramp 1 3 4",
                   "ramp 1 2 0",
                   "hold 31 1",
                   "hold 30 3601",
                   "sine 1 2 0.001",
                   "rise 1 2 1",
                   "steps 0 2 0.10 junk",
                   "hold -2 1",
                   "hold 0 9999999999999999",
                   "wait G35 change\nhold 2 2",
                   "wait G53 rising",
                   "wait 53 x\nhold 1 1",
                   "wait G53 high 1 1000\nhold 2 2",
                   "out G31 voltage > 2\nhold 1 1",
                   "out G53 current > 0.001 0.1\nhold 1 1",
                   "out 53 power >= 1\nwait 53 high\nhold 1 1",
                   "out 53 power < 2\nout 53 current > 1\nhold 1 1",
                   "hold 1 1\nout G53 power > 1",
                   "out G53 voltage > 2000000\nhold 1 1"}) {
    assert(plan.compile(bad) && !plan.size());
  }
  std::string tooMany;
  for (int j = 0; j < 33; ++j) tooMany += "hold 1 1\n";
  assert(plan.compile(tooMany) && plan.compile(std::string(1537, '#')));
  assert(!plan.compile("out G54 voltage >= 3.30 0.10\nout G50 power < 5 1\nhold 2 1"));
  assert(plan.output(0).level(3300, false) && plan.output(0).level(3201, true) &&
         !plan.output(0).level(3200, true));
  assert(!plan.output(1).level(5000, false) && plan.output(1).level(5999, true) &&
         !plan.output(1).level(6000, true));
}
void triggers() {
  TriggerWait wait;
  for (auto event : {Trigger::Rising, Trigger::Falling, Trigger::Change, Trigger::High, Trigger::Low}) {
    pin[53] = event == Trigger::Falling || event == Trigger::Low;
    wait.arm({53, event, 200, 20, PinMode::PullDown}, gpio, UINT32_MAX - 10);
    assert(wait.poll(0) == TriggerWait::Waiting);
    pin[53] ^= 1;
    assert(wait.poll(1) == TriggerWait::Waiting);
    pin[53] ^= 1;
    assert(wait.poll(4) == TriggerWait::Waiting);
    pin[53] ^= 1;
    assert(wait.poll(7) == TriggerWait::Waiting && wait.poll(26) == TriggerWait::Waiting);
    assert(wait.poll(27) == TriggerWait::Fired);
    wait.release();
    assert(mode[53] == PinMode::Release);
  }
  pin[53] = 1;
  wait.arm({53, Trigger::Rising, 100, 10}, gpio, 0);
  assert(wait.poll(99) == TriggerWait::Waiting && wait.poll(100) == TriggerWait::Timeout);
  wait.release();
}
void playback() {
  setup();
  VoltageScript plan;
  auto id = controller.snapshot().session;
  assert(!plan.compile("hold 1 1\nhold 30 1") && !controller.startScript(id, plan));
  assert(
      !plan.compile("out G54 current >= 0.500 0.025\nout G49 voltage > 3\nout G50 power <= 2\nwait G53 "
                    "rising 2 20 down\nhold 2 1"));
  pin[53] = 0;
  float live[] = {3.3f, .6f, 1.98f};
  memcpy(data.data() + 16, live, sizeof(live));
  dump(1249);
  assert(!controller.startScript(id + 1, plan) && controller.startScript(id, plan));
  assert(controller.next(1250).bytes[2] == All && controller.snapshot().waitingPin == 53);
  assert(pin[54] && pin[49] && pin[50]);
  pin[53] = 1;
  controller.next(1260);
  controller.next(1280);
  assert(controller.next(1300).bytes[2] == Voltage && controller.snapshot().waitingPin == -1);
  assert(controller.stopProgram(id) && !pin[54] && !pin[49] && !pin[50]);
  assert(!plan.compile("out G54 current > 0\nwait G53 falling 0.1 20 up\nhold 1 1"));
  assert(controller.startScript(id, plan));
  controller.next(1350);
  assert(pin[54]);
  controller.next(1450);
  assert(controller.snapshot().message == de::triggerTimeout && !pin[54] && mode[53] == PinMode::Release);
  dump(1499);
  assert(controller.startScript(id, plan));
  controller.next(1500);
  assert(controller.submit({Output, 0}, id) && !pin[54] && mode[53] == PinMode::Release);
  assert(controller.next(1550).bytes[2] == Output);
  controller.disconnect("test");
  setup();
  id = controller.snapshot().session;
  assert(!plan.compile("repeat 2\nhold 3.30 0.2\nwait G53 low 1 0\nhold 3.30 0.2"));
  assert(controller.startScript(id, plan));
  for (unsigned t = 1250; t <= 2150; t += 50) {
    dump(t);
    pin[53] = !(t == 1500 || t == 1950);
    assert(controller.next(t).bytes[2] == All);
    if (t == 1450 || t == 1900) assert(controller.snapshot().waitingPin == 53);
  }
  assert(!controller.snapshot().running && controller.snapshot().message == de::complete);
  assert(!plan.compile("out 54 voltage > 0\nhold 3.30 1"));
  assert(controller.startScript(id, plan));
  controller.next(2200);
  assert(pin[54]);
  controller.next(2501);
  assert(!pin[54] && !controller.snapshot().running);
}
void libraryTest() {
  auto dir = std::filesystem::temp_directory_path() / "dps-script-XXXXXX";
  auto path = dir.string();
  assert(mkdtemp(path.data()));
  ScriptLibrary storage;
  storage.unavailable("nonempty");
  assert(scriptList(storage).find("\"writable\":0,\"storage\":\"nonempty\"") != std::string::npos);
  storage.load(path.c_str());
  assert(scriptList(storage).find("\"writable\":1,\"storage\":\"ready\"") != std::string::npos);
  auto request = [&](std::string text) { return scriptRequest(text, storage, controller); };
  auto initial = storage.get(0);
  auto save = "save,0," + std::to_string(initial.revision()) + "\nTest\nhold 2 5";
  assert(request(save).status == 200 && request(save).status == 409);
  ScriptLibrary reopened;
  reopened.load(path.c_str());
  auto modified = reopened.get(0);
  assert(modified.name == "Test" && modified.source == "hold 2 5");
  assert(request("reset,0," + std::to_string(modified.revision())).status == 200);
  assert(storage.get(0).source == initial.source);
  assert(request("check\nwait 99 rising\nhold 0 1").status == 400);
  assert(std::filesystem::remove(path));
}
}  // namespace
int main(int argc, char** argv) {
  if (argc == 2 || argc == 3) {
    setup();
    scripts.load(argv[1]);
    std::string request{std::istreambuf_iterator<char>(std::cin), {}};
    auto reply = scriptRequest(request, scripts, controller, argc == 3);
    std::cout << reply.status << "\n" << reply.body;
    return 0;
  }
  language();
  triggers();
  playback();
  libraryTest();
  std::cout << "Script compiler, GPIO, playback, API and storage passed.\n";
}
