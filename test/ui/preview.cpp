#include "App.h"
#include "scripting/ScriptLibrary.h"
#include <filesystem>
#include "network/C6Firmware.h"
#include "../WifiQrMock.h"
#include <lvgl.h>
#include <fstream>
#include <vector>
#include <cmath>
namespace dps {
Controller device;
bool saveLanguage(bool) { return true; }
Network network;
bool c6::request() { std::abort(); }
}  // namespace dps
using namespace dps;
static Sample storage[2 * History];
alignas(128) static uint16_t screen[720 * 1280];
static uint32_t now = 0;
void capture(const char* name, int battery = 83) {
  refreshUi(now, battery);
  lv_tick_inc(100);
  lv_timer_handler();
  lv_refr_now(nullptr);
  std::ofstream out(name, std::ios::binary);
  out << "P6\n720 1280\n255\n";
  for (auto c : screen) {
    out.put((c >> 8) & 248);
    out.put((c >> 3) & 252);
    out.put((c << 3) & 248);
  }
}
lv_obj_t* findKey(lv_obj_t* o, const char* text) {
  if (lv_obj_check_type(o, &lv_label_class) && !strcmp(lv_label_get_text(o), text))
    return lv_obj_get_parent(o);
  for (unsigned i = 0; i < lv_obj_get_child_count(o); ++i)
    if (auto k = findKey(lv_obj_get_child(o, i), text)) return k;
  return nullptr;
}
void click(const char* label) {
  auto* o = findKey(lv_screen_active(), label);
  if (!o || lv_obj_has_state(o, LV_STATE_DISABLED)) {
    fprintf(stderr, "Cannot click %s\n", label);
    std::abort();
  }
  lv_obj_send_event(o, LV_EVENT_CLICKED, nullptr);
  lv_tick_inc(60);
  lv_timer_handler();
}
lv_obj_t* activeSlider() {
  auto* p = findKey(lv_screen_active(), "Setzen");
  return lv_obj_get_child_by_type(lv_obj_get_parent(p), 0, &lv_slider_class);
}
void drag(lv_obj_t* slider, int percent) {
  static lv_indev_data_t touch{};
  static auto* pointer = lv_indev_create();
  lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(pointer, [](lv_indev_t*, lv_indev_data_t* data) { *data = touch; });
  lv_obj_update_layout(slider);
  lv_area_t a;
  lv_obj_get_coords(slider, &a);
  touch.point = {a.x1, (a.y1 + a.y2) / 2};
  touch.state = LV_INDEV_STATE_PRESSED;
  lv_indev_read(pointer);
  touch.point.x += (a.x2 - a.x1) * percent / 100;
  lv_indev_read(pointer);
  touch.state = LV_INDEV_STATE_RELEASED;
  lv_indev_read(pointer);
}
int main() {
  lv_init();
  alignas(128) static uint8_t pool[2097152];
  if (!lv_mem_add_pool(pool, sizeof(pool))) return 1;
  auto* display = lv_display_create(720, 1280);
  lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(display, screen, nullptr, sizeof(screen), LV_DISPLAY_RENDER_MODE_FULL);
  lv_display_set_flush_cb(display,
                          [](lv_display_t* d, const lv_area_t*, uint8_t*) { lv_display_flush_ready(d); });
  std::filesystem::create_directories(".pio/preview/scripts");
  scripts.load(".pio/preview/scripts");
  if (scripts.change(
          6, scripts.get(6).revision(),
          {"GPIO ramp",
           "repeat 3\nout G54 current >= 0.500 0.025\nwait G53 rising 30 20 down\n"
           "ramp 0.00 3.30 4\nhold 3.30 2\nramp 3.30 1.00 2\ntriangle 1.00 3.30 0.25\nramp 1.00 0.00 2",
           true}))
    return 39;
  device.init(storage, [](int, PinMode) { return 0; });
  showSplash();
  initUi(storage + History);
  lv_tick_inc(600);
  capture(".pio/splash.ppm");
  if (!findKey(lv_layer_top(), "M5STACK TAB5")) return 37;
  lv_tick_inc(900);
  now += 900;
  refreshUi(now, 100);
  lv_tick_inc(400);
  now += 400;
  device.setUsb({UsbStage::Waiting, 0, 0, 0, 0, 0, true});
  capture(".pio/offline.ppm", 100);
  if (lv_obj_get_child_count(lv_layer_top())) return 38;
  auto* usb = findKey(lv_screen_active(), LV_SYMBOL_USB);
  auto* wifi = findKey(lv_screen_active(), LV_SYMBOL_WIFI);
  if (!usb || !wifi || lv_obj_get_x(usb) + lv_obj_get_width(usb) >= lv_obj_get_x(wifi)) return 6;
  auto* icon = lv_obj_get_child(usb, 0);
  const auto offlineColor = lv_obj_get_style_text_color(icon, LV_PART_MAIN);
  device.setUsb({UsbStage::Connected, 0x2e3c, 0x5740, 1, 0, 0, true});
  device.connect(0);
  std::ifstream in("test/capture.bin", std::ios::binary);
  std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
  if (bytes.empty()) return 1;
  device.feed(bytes.data(), bytes.size(), 0);
  NetworkInfo net;
  net.ready = net.server = true;
  net.busy = false;
  strcpy(net.name, "DPS-150-1234");
  strcpy(net.password, "TEST-ONLY");
  strcpy(net.apIp, "192.168.4.1");
  strcpy(net.code, "12345678");
  net.message = de::accessPoint;
  network.publish(net);
  // Show the first setup with the output off before replaying the live trace.
  auto idle = bytes;
  idle[4 + 107] = 0;
  memset(idle.data() + 16, 0, 12);
  idle[143] = checksum(idle.data() + 2, 141);
  now += 100;
  device.feed(idle.data(), 144, now);
  refreshUi(now, 83);
  click(LV_SYMBOL_USB);
  now += 50;
  capture(".pio/settings-en.ppm");
  click(LV_SYMBOL_CLOSE);
  click("Current limit");
  now += 50;
  capture(".pio/limit-en.ppm");
  click(LV_SYMBOL_CLOSE);
  click("Set voltage");
  now += 50;
  capture(".pio/voltage-en.ppm");
  click(LV_SYMBOL_CLOSE);
  click(LV_SYMBOL_POWER "  ON");
  now += 50;
  capture(".pio/confirm-en.ppm");
  click(LV_SYMBOL_CLOSE);
  click("Memory");
  now += 50;
  capture(".pio/memory-en.ppm");
  click("Use setpoints");
  now += 50;
  capture(".pio/save-en.ppm");
  click(LV_SYMBOL_CLOSE);
  click(LV_SYMBOL_WIFI);
  now += 50;
  capture(".pio/wifi-en.ppm");
  click("Client");
  now += 50;
  capture(".pio/client-en.ppm");
  click(LV_SYMBOL_CLOSE);
  for (int k = 0; k < 330; ++k) {
    now += 50;
    float amps = .35f + .12f * sin(k * .13f) + (k % 120 > 60 ? .35f : 0);
    float live[] = {3.3f - .05f * amps, amps, amps * 3.3f};
    memcpy(bytes.data() + 16, live, 12);
    bytes[143] = checksum(bytes.data() + 2, 141);
    device.next(now);
    device.feed(bytes.data(), 144, now);
  }
  capture(".pio/live.ppm");
  // The voltage trace uses a 0..4 V scale for this fixture.
  for (const char* tick : {"4 V", "3", "2", "1", "0", "-15 s", "0 s"})
    if (!findKey(lv_screen_active(), tick)) return 33;
  const auto edge = lv_color_to_u16(lv_color_hex(0x52718a));
  for (int y = 580; y < 994; ++y)
    if (screen[y * 720 + 703] != edge) return 34;
  if (lv_color_eq(offlineColor, lv_obj_get_style_text_color(icon, LV_PART_MAIN))) return 7;
  if (!findKey(lv_screen_active(), "Memory")) return 25;
  click("Prog.");
  click("Ramp up");
  now += 100;
  capture(".pio/program.ppm");
  click("My scripts");
  click("GPIO ramp");
  now += 100;
  capture(".pio/scripts.ppm");
  if (!findKey(lv_screen_active(), "OUT    G54")) return 40;
  click("Start program");
  if (!device.snapshot().running || !device.stopProgram(device.snapshot().session)) return 41;
  now += 100;
  refreshUi(now, 83);
  click("Prog.");
  click("Templates");
  click(LV_SYMBOL_CLOSE);
  click(LV_SYMBOL_USB);
  now += 100;
  refreshUi(now, 83);
  click("USB-C   /   DPS emulation   OFF");
  if (device.snapshot().bridge != Bridge::Starting) return 26;
  device.bridgeReady();
  now += 100;
  capture(".pio/bridge.ppm");
  click(LV_SYMBOL_CLOSE);
  now += 1500;
  if (device.next(now).size) return 28;
  capture(".pio/read-only.ppm");
  if (!findKey(lv_screen_active(), en::pcLast) || !findKey(lv_screen_active(), "3.27") ||
      !lv_obj_has_state(findKey(lv_screen_active(), "Set voltage"), LV_STATE_DISABLED) ||
      !lv_obj_has_state(findKey(lv_screen_active(), LV_SYMBOL_STOP "  OFF"), LV_STATE_DISABLED))
    return 29;
  click(LV_SYMBOL_USB);
  now += 100;
  capture(".pio/bridge-late.ppm");
  click("USB-C   /   DPS emulation   ON");
  if (device.snapshot().bridge != Bridge::Stopping) return 27;
  device.disconnect("test");
  device.connect(now);
  device.feed(bytes.data(), bytes.size(), now);
  click("Deutsch");
  now += 100;
  capture(".pio/settings.ppm");
  click(LV_SYMBOL_CLOSE);
  click("Speicher");
  capture(".pio/memory.ppm");
  click("5.00 V");
  click("4");
  click("Weiter");
  click(LV_SYMBOL_CLOSE);
  if (device.snapshot().busy) return 16;
  click("Prog.");
  click("Rampe auf");
  now += 100;
  capture(".pio/ramp.ppm");
  click("Periodisch");
  if (!findKey(lv_screen_active(), de::repeat)) return 35;
  click("Sinus");
  click("Einmalig");
  if (!findKey(lv_screen_active(), de::once)) return 36;
  click("+");
  capture(".pio/sine.ppm");
  click(LV_SYMBOL_CLOSE);
  if (device.snapshot().busy) return 17;
  click("Stromlimit");
  auto* amps = activeSlider();
  if (!amps || lv_slider_get_max_value(amps) != device.snapshot().limit(Current)) return 8;
  drag(amps, 42);
  auto ma = lv_slider_get_value(amps);
  if (ma < 2050 || ma > 2150 || device.snapshot().busy) return 9;
  click("+ 0.001");
  if (lv_slider_get_value(amps) != ma + 1) return 10;
  capture(".pio/current.ppm");
  click(LV_SYMBOL_CLOSE);
  if (device.snapshot().busy) return 11;
  click("Sollspannung");
  auto* volts = activeSlider();
  if (!volts || lv_slider_get_max_value(volts) * 10 != device.snapshot().limit(Voltage)) return 12;
  drag(volts, 75);
  if (lv_slider_get_value(volts) < 870 || device.snapshot().busy) return 13;
  click("5");
  click(".");
  click("2");
  click("5");
  capture(".pio/edit.ppm");
  if (lv_slider_get_value(volts) != 525) return 14;
  lv_slider_set_value(volts, 524, LV_ANIM_OFF);
  lv_obj_send_event(volts, LV_EVENT_VALUE_CHANGED, nullptr);
  click("+ 0.01");
  if (device.snapshot().busy) return 15;
  click("Setzen");
  if (!device.snapshot().busy) return 2;
  const auto cmd = device.next(now + 50);
  if (cmd.size != 9 || cmd.bytes[2] != Voltage || number(cmd.bytes + 4) != 5.25f) return 3;
  click(LV_SYMBOL_STOP "  AUS");
  if (device.next(now + 100).bytes[2] != Output) return 4;
  click(LV_SYMBOL_WIFI);
  click("Client");
  now += 150;
  capture(".pio/wifi-german.ppm");
  auto* panel = findKey(lv_screen_active(), "Kein WLAN gewählt");
  if (!panel) return 30;
  bool checked = false;
  for (unsigned j = 0; j < lv_obj_get_child_count(panel); ++j) {
    auto* label = lv_obj_get_child(panel, j);
    if (!lv_obj_check_type(label, &lv_label_class) || strcmp(lv_label_get_text(label), de::noNetwork))
      continue;
    const auto* font = lv_obj_get_style_text_font(label, LV_PART_MAIN);
    for (char32_t letter : std::u32string(U"ÄÖÜäöüß")) {
      lv_font_glyph_dsc_t glyph{};
      if (!lv_font_get_glyph_dsc(font, &glyph, letter, 0) || glyph.is_placeholder || !glyph.box_w) return 31;
    }
    checked = true;
  }
  if (!checked) return 32;
  if (!lv_obj_has_state(findKey(lv_screen_active(), "Anwenden"), LV_STATE_DISABLED)) return 18;
  click("QR-Code scannen");
  now += 150;
  capture(".pio/scanner.ppm");
  if (wifiqr::testStarts != 1) return 19;
  strcpy(wifiqr::testCredentials.ssid, "Testnetz");
  strcpy(wifiqr::testCredentials.password, "Testwlan-1234");
  wifiqr::testState = wifiqr::State::Found;
  now += 150;
  capture(".pio/client.ppm");
  if (!findKey(lv_screen_active(), "Testnetz") || !wifiqr::testStops) return 20;
  click("AP + Client");
  click("Mit Passwort");
  click("Anwenden");
  WifiPlan plan;
  if (!network.take(plan) || !plan.open || plan.mode != WifiMode::Both ||
      strcmp(plan.scanned.ssid, "Testnetz"))
    return 21;
  net.open = true;
  net.mode = WifiMode::Both;
  net.message = de::wifiConnected;
  strcpy(net.client, "Testnetz");
  strcpy(net.staIp, "192.168.1.34");
  network.publish(net);
  now += 150;
  capture(".pio/wifi.ppm");
  click("QR-Code scannen");
  click("Zurück");
  if (wifiqr::testStops != 2) return 22;
  c6::monitor.set({{3, 0, 7}, c6::Stage::Ready});
  click(LV_SYMBOL_CLOSE);
  click(LV_SYMBOL_USB);
  now += 100;
  capture(".pio/settings-end.ppm");
  click("USB freigeben");
  if (!device.snapshot().paused) return 5;
  device.disconnect("test");
  click(LV_SYMBOL_SETTINGS);
  click("C6-Firmware");
  now += 100;
  capture(".pio/c6.ppm");
  if (!findKey(lv_screen_active(), "C6-Firmware installieren")) return 23;
  click(LV_SYMBOL_CLOSE);
  c6::monitor.set({{1, 0, 0}, c6::Stage::Installing, 58});
  now += 100;
  capture(".pio/c6-progress.ppm");
  if (!lv_obj_is_hidden(findKey(lv_screen_active(), LV_SYMBOL_CLOSE))) return 24;
  return 0;
}
