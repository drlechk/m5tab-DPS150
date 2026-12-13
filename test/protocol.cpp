#include "control/Controller.h"
#include "web/WebCommand.h"
#include "control/SerialBridge.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <vector>

using namespace dps;
using Bytes = std::vector<uint8_t>;
void expect(Packet p, Bytes bytes) {
  assert(p.size == bytes.size());
  assert(std::equal(bytes.begin(), bytes.end(), p.bytes));
}
void commands() {
  expect(encode(0xc1, 0, 1), {0xf1, 0xc1, 0, 1, 1, 2});
  expect(encode(0xb0, 0, 5), {0xf1, 0xb0, 0, 1, 5, 6});
  expect(read(All), {0xf1, 0xa1, 0xff, 1, 0, 0});
  expect(write({Voltage, 5000}), {0xf1, 0xb1, 0xc1, 4, 0, 0, 0xa0, 0x40, 0xa5});
  expect(write({Current, 1000}), {0xf1, 0xb1, 0xc2, 4, 0, 0, 0x80, 0x3f, 0x85});
  expect(write({Output, 0}), {0xf1, 0xb1, 0xdb, 1, 0, 0xdc});
  expect(write({Output, 1}), {0xf1, 0xb1, 0xdb, 1, 1, 0xdd});
  Request r;
  assert(parseRequest("9,219,1,3300,1000", r) && r.mv == 3300 && r.ma == 1000);
  assert(parseRequest("9,193,5250", r) && r.command.reg == Voltage && r.command.value == 5250);
  assert(parseRequest("9,1,6,5500,750", r) && r.command.reg == SaveSlot && r.ma == 750);
  assert(parseRequest("9,3,2000,4000,100", r) && r.command.reg == RunProgram);
  assert(parseRequest("9,4,0", r) && !parseRequest("9,2,7,5,0", r));
  for (auto bad : {"", "9,219,1", "9,219,1,3300", "9,193,5250,x", "9,193,-10", "9,193,30001", "9,193,",
                   "0,999,1", ",1,1", "9,193,10.5", "9,193,1000junk", "9,193,4294967296"})
    assert(!parseRequest(bad, r));
}
void packets(const Bytes& data) {
  for (size_t chunk = 1; chunk <= data.size(); ++chunk) {
    Parser parser;
    State s;
    int frames = 0;
    for (size_t i = 0; i < data.size(); i += chunk)
      parser.feed(data.data() + i, std::min(chunk, data.size() - i), [&](auto reg, auto p, auto n) {
        ++frames;
        assert(decode(s, reg, p, n, 42));
      });
    assert(parser.errors == 0 && frames == 39 && s.seq == 8);
    assert(s.identified() && !strcmp(s.hardware, "V1.0") && !strcmp(s.firmware, "V1.2"));
    assert(s.mv == 3300 && s.ma == 1000 && s.ovp == 30000 && s.ocp == 5100);
    assert(s.output && !s.protection && s.mode == 1 && s.maxI == 5100 && s.maxV == 11743);
    assert(milli(s.live.v) == 3300 && milli(s.input) == 11943 && milli(s.temp) == 27463);
    assert(std::abs(s.ah - 1.358025e-5) < 1e-10 && std::abs(s.wh - 3.218594e-5) < 1e-10);
  }
  Bytes corrupt{0x10, 0xaa, 0xf0, 0xf0, 0xa1, 0xc3, 12};
  corrupt.insert(corrupt.end(), data.begin(), data.end());
  Parser parser;
  State s;
  parser.feed(corrupt.data(), corrupt.size(), [&](auto r, auto p, auto n) { decode(s, r, p, n, 123); });
  assert(parser.errors == 1 && s.seq == 8);
  assert(!decode(s, All, data.data() + 4, 109, 0));
  assert(!decode(s, Live, data.data() + 16, 11, 0));
  assert(!decode(s, Output, data.data(), 1, 0));
  auto bad = data;
  float nan = NAN;
  memcpy(bad.data() + 16, &nan, 4);
  bad[111] = 0;
  assert(!decode(s, All, bad.data() + 4, 139, 0) && s.output && s.seq == 8);
}
struct MockExpander {
  uint8_t level = 0x81, direction = 0xb1, highZ = 0x06;
  bool stuck = false;
  bool digitalWrite(int pin, bool value) {
    assert(pin == 3 && value);
    level |= 8;
    return true;
  }
  bool setHighImpedance(int pin, bool value) {
    assert(pin == 3 && !value);
    highZ &= ~8;
    return true;
  }
  bool setDirection(int pin, bool value) {
    assert(pin == 3 && value && (level & 8));
    if (!stuck) direction |= 8;
    return true;
  }
  bool readRegister(int reg, uint8_t* v, size_t n) {
    assert(n == 1);
    *v = reg == 3 ? direction : reg == 5 ? level : highZ;
    return true;
  }
};
void controller(Bytes data) {
  MockExpander io;
  assert(enableUsbPower(io) && io.level == 0x89 && io.direction == 0xb9 && io.highZ == 6);
  io.direction = 0xb1;
  io.stuck = true;
  assert(!enableUsbPower(io));
  static Sample ring[History], copy[History];
  Controller d;
  d.init(ring);
  UsbStatus u{UsbStage::Other, 0x1234, 0xabcd, 1};
  assert(!u.candidate());
  u = {UsbStage::Connected, 0x2e3c, 0x5740, 1};
  assert(u.candidate());
  d.setUsb(u);
  d.connect(0u - 900);  // also exercise the millisecond counter wrapping during startup
  assert(!strcmp(d.snapshot().usbLabel(), "USB verbunden") && !d.snapshot().online);
  auto id = d.snapshot().session;
  assert(!d.submit({Voltage, 5000}, id));
  assert(!d.next(0u - 851).size);
  assert(d.next(0u - 850).bytes[1] == 0xc1);
  assert(!d.next(0u - 351).size);
  assert(d.next(0u - 350).bytes[1] == 0xb0);
  assert(!d.next(149).size);
  assert(d.next(150).bytes[2] == Model);
  assert(d.next(200).bytes[2] == Hardware);
  assert(d.next(250).bytes[2] == Firmware);
  assert(d.next(300).bytes[2] == All);
  d.feed(data.data(), data.size(), 305);
  auto s = d.snapshot();
  assert(s.online && s.limit(Voltage) == 11740 && s.limit(Current) == 5000);
  for (auto c : {Command{Voltage, 11750},
                 {Voltage, 3333},
                 {Current, 5001},
                 {Current, -1},
                 {Ovp, 0},
                 {Ocp, 5101},
                 {Model, 0},
                 {Output, 2}})
    assert(!s.allows(c));
  assert(!d.submit({Output, 1}, id, 3200, 1000));
  assert(!d.submit({Output, 1}, id - 1, 3300, 1000));
  assert(d.submit({Output, 1}, id, 3300, 1000));
  assert(d.submit({Output, 0}, id));  // Off preempts even a queued On
  expect(d.next(350), {0xf1, 0xb1, 0xdb, 1, 0, 0xdc});
  assert(!d.submit({Current, 2500}, id));
  d.next(400);
  data[111] = 0;
  auto dump = [&](uint32_t t) {
    data[143] = checksum(data.data() + 2, 141);
    d.feed(data.data(), 144, t);
  };
  dump(405);
  assert(!d.snapshot().busy && !d.snapshot().output);
  assert(d.submit({Output, 1}, id, 3300, 1000));
  data[112] = 1;
  dump(410);
  assert(d.next(450).bytes[1] == 0xa1);
  assert(!d.submit({Output, 1}, id, 3300, 1000));
  data[112] = 0;
  dump(460);
  assert(d.submit({Voltage, 5000}, id));
  assert(d.next(500).bytes[1] == 0xb1);
  d.next(550);
  dump(600);
  assert(d.snapshot().busy && d.snapshot().mv == 3300);
  d.next(1400);
  assert(!d.snapshot().busy && d.snapshot().message[0]);
  d.next(1800);
  assert(!d.snapshot().online && !d.submit({Current, 1000}, id));
  assert(d.submit({Output, 0}, id));
  d.disconnect("test");
  d.connect(2000);
  assert(!d.next(2001).size && !d.snapshot().online);
  d.feed(data.data(), data.size(), 2010);
  assert(!d.submit({Voltage, 5000}, id));
  for (size_t k = 0; k < History + 5; ++k) dump(2020 + k);
  assert(d.copy(copy, History, 0, s) == History && copy[0].ms == 2025 &&
         copy[History - 1].ms == 2024 + History);
  assert(d.copy(copy, 64, s.seq - 2, s) == 2 && copy[1].ms == 2024 + History);
  dump(6501);
  assert(!d.expired(6500));
  d.next(6500);
  assert(d.snapshot().online);
  d.pause(true);
  assert(!d.snapshot().online && !d.next(4500).size);
}
void programs(Bytes data) {
  Controller d;
  static Sample samples[History];
  d.init(samples);
  d.connect(0);
  for (auto t : {50, 550, 1050, 1100, 1150, 1200}) d.next(t);
  d.feed(data.data(), data.size(), 1205);
  auto s = d.snapshot();
  auto id = s.session;
  for (auto p : s.presets) assert((p == Preset{5000, 1000}));
  auto dump = [&](uint32_t t) {
    data[143] = checksum(data.data() + 2, 141);
    d.feed(data.data(), 144, t);
  };
  assert(!d.submit({Memory1, 1500}, id));
  assert(!d.memory(id, 0, {1200, 40}, true));  // output active
  data[111] = 0;
  dump(1210);
  assert(!d.memory(id, 6, {1500, 500}, true));
  assert(!d.memory(id, 1, {1501, 500}, true));
  assert(!d.memory(id, 5, {1500, 500}, false));  // changed since displayed
  assert(!d.startProgram(id, {1000, 3000, 100}));
  assert(d.memory(id, 5, {1500, 500}, true));
  auto verify = [&](uint32_t t, int reg, int value, int offset) {
    auto packet = d.next(t);
    assert(packet.size == 9 && packet.bytes[1] == 0xb1 && packet.bytes[2] == reg);
    assert(milli(number(packet.bytes + 4)) == value);
    memcpy(data.data() + offset, packet.bytes + 4, 4);
    dump(t + 2);
    assert(d.snapshot().busy);
    assert(d.next(t + 50).bytes[2] == All);
    dump(t + 54);
  };
  verify(1250, 0xd0, 500, 76);
  verify(1350, 0xcf, 1500, 72);
  s = d.snapshot();
  assert(!s.busy && s.mv == 3300 && s.ma == 1000 && s.presets[5].ma == 500);
  assert(d.memory(id, 5, {1500, 500}, false));
  verify(1450, Current, 500, 12);
  verify(1550, Voltage, 1500, 8);
  assert(!d.snapshot().output && !d.snapshot().busy);
  data[111] = 1;
  dump(1610);
  for (Program bad : {Program{0, 2000, 0}, {0, 2000, 510}, {0, 2000, 115}, {100, 100, 100}, {0, 12000, 100}})
    assert(!d.startProgram(id, bad));
  Program wave{1000, 3000, 500};
  assert(wave.voltage(0) == 1000 && wave.voltage(500) == 2000 && wave.voltage(1000) == 3000 &&
         wave.voltage(2000) == 1000);
  assert(d.startProgram(id, wave));
  assert(!d.submit({Current, 2000}, id));
  for (int t = 0; t <= 2000; t += 100) verify(1650 + t, Voltage, wave.voltage(t), 8);
  assert(d.stopProgram(id) && !d.snapshot().busy && d.snapshot().output);
  assert(d.next(3750).bytes[1] == 0xa1);
  assert(d.startProgram(id, wave));
  assert(d.submit({Output, 0}, id));
  assert(!d.snapshot().running && d.next(3800).bytes[2] == Output);
  d.next(3850);
  data[111] = 0;
  dump(3860);
  data[111] = 1;
  dump(3870);
  assert(d.startProgram(id, wave));
  assert(d.next(4300).bytes[1] == 0xa1 && !d.snapshot().running);
  dump(4310);
  assert(d.startProgram(id, wave));
  data[112] = 1;
  dump(4320);
  assert(!d.snapshot().running);
  data[112] = 0;
  dump(4330);
  assert(d.startProgram(id, wave));
  d.disconnect("test");
  assert(!d.snapshot().running && !d.next(4500).size);
}
void bridge(const Bytes& data) {
  HostFrames parser;
  std::vector<Bytes> sent;
  auto sink = [&](const uint8_t* b, size_t n) {
    sent.emplace_back(b, b + n);
    return true;
  };
  // Split, concatenated and damaged frames from both reference clients.
  Bytes stream{0,    0x7e, 0xf1, 0xa1, 0xde, 0,    0xde, 0xf1, 0xb1, 0xdb, 1, 1,    0,    0xf1,
               0xa1, 0xff, 1,    0,    0,    0xf1, 0xb1, 0xc1, 4,    0,    0, 0xa0, 0x40, 0xa5};
  for (auto byte : stream) assert(parser.push(byte, 0, sink));
  assert(sent.size() == 3 && sent.front().size() == 5);
  expect(read(All), sent[1]);
  expect(write({Voltage, 5000}), sent[2]);
  assert(parser.push(0xf1, 0, sink));
  assert(parser.push(0xb1, 1, sink));
  Bytes full(260, 0xf1);
  full[3] = 255;
  full.back() = checksum(full.data() + 2, 257);
  for (auto byte : full) assert(parser.push(byte, 300, sink));
  assert(sent.size() == 4 && sent.back() == full);

  Controller d;
  static Sample samples[History];
  d.init(samples);
  d.connect(0);
  auto id = d.snapshot().session;
  assert(!d.setBridge(true, id));
  d.feed(data.data(), data.size(), 25);
  assert(!d.setBridge(true, id - 1));
  assert(d.startProgram(id, {1000, 3000, 100}) && !d.setBridge(true, id));
  assert(d.stopProgram(id) && d.setBridge(true, id));
  assert(!d.next(500).size);
  d.bridgeReady();
  assert(!d.expired(9000) && !d.next(9000).size && !d.snapshot().online);
  assert(d.snapshot().showValues() && d.snapshot().message == de::pcLast);
  uint8_t live[17] = {0xf0, 0xa1, Live, 12};
  memcpy(live + 4, data.data() + 16, 12);
  live[16] = checksum(live + 2, 14);
  d.feed(live, sizeof(live), 9050);
  assert(!d.next(9051).size && d.snapshot().message == de::pcPartial);
  assert(d.snapshot().showValues() && !d.snapshot().online && d.snapshot().live.ms == 9050);
  d.feed(data.data(), data.size(), 9100);
  assert(d.snapshot().online && !d.next(9200).size);
  assert(!d.submit({Output, 0}, id) && !d.submit({Voltage, 5000}, id));
  assert(!d.reserveRestart() && !d.startProgram(id, {1000, 3000, 100}));
  d.pause(true);
  assert(!d.snapshot().paused && d.setBridge(false, id) && !d.next(9300).size);
  d.disconnect("test");
  d.connect(9500);
  assert(!d.snapshot().pcControl() && d.next(9550).bytes[1] == 0xc1);
}
void shapes() {
  Request r;
  assert(parseRequest("9,3,2000,4000,100,3", r) && r.shape == Shape::Rise);
  assert(!parseRequest("9,3,2000,4000,100,6", r) && !parseRequest("9,219,1,1000,100,3", r));
  Program p{1000, 3000, 500, Shape::Rise};
  assert(p.voltage(500) == 1500 && p.voltage(1500) == 2500 && p.voltage(2500) == 3000);
  assert(!p.done(1999) && p.done(2000));
  p.shape = Shape::Fall;
  assert(p.voltage(0) == 3000 && p.voltage(500) == 2500 && p.voltage(2500) == 1000);
  p.shape = Shape::Steps;
  assert(p.voltage(199) == 1000 && p.voltage(200) == 1200 && p.voltage(2000) == 3000);
  p.shape = Shape::Square;
  assert(p.voltage(999) == 1000 && p.voltage(1000) == 3000 && p.voltage(2000) == 1000);
  p.shape = Shape::Triangle;
  assert(p.voltage(500) == 2000 && p.voltage(1000) == 3000 && p.voltage(1500) == 2000);
  assert(!p.done(2000));
  assert(parseRequest("9,3,2000,4000,100,0,0", r) && r.playback == Playback::Once);
  assert(parseRequest("9,3,2000,4000,100,3,1", r) && r.playback == Playback::Repeat);
  assert(!parseRequest("9,3,2000,4000,100,0,2", r));
  for (int i = 0; i < int(Shape::Count); ++i) {
    p.shape = Shape(i);
    p.playback = Playback::Once;
    assert(!p.done(1999) && p.done(2000));
    assert(p.voltage(2000) == (p.shape == Shape::Rise || p.shape == Shape::Steps ? 3000 : 1000));
    p.playback = Playback::Repeat;
    assert(!p.done(2000) && p.voltage(0) == p.voltage(2000));
    assert(p.voltage(2120) == p.voltage(120));
  }
}
int main() {
  std::ifstream in("test/capture.bin", std::ios::binary);
  Bytes data((std::istreambuf_iterator<char>(in)), {});
  assert(data.size() > 144);
  commands();
  packets(data);
  bridge(data);
  shapes();
  controller(data);
  programs(data);
  std::ifstream fw16("test/dps150p.bin", std::ios::binary);
  Bytes second((std::istreambuf_iterator<char>(fw16)), {});
  Controller usb;
  static Sample samples[History];
  usb.init(samples);
  usb.connect(0);
  for (auto byte : second) usb.feed(&byte, 1, 1000);
  auto state = usb.snapshot();
  assert(state.online && state.errors == 0 && !strcmp(state.model, "DPS-150P") &&
         !strcmp(state.firmware, "V1.6"));
  assert(state.mv == 5000 && state.ma == 1000 && !state.output);
  std::cout << "Protocol, replay, session and controls passed.\n";
}
