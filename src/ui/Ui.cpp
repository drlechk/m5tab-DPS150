#include "App.h"
#include "ui/Language.h"
#include "network/C6Firmware.h"
#include "hardware/WifiQrScanner.h"
#include "ui/DisplayLayout.h"
#include "scripting/ScriptLibrary.h"
#include <lvgl.h>
#include <cstdio>
#include <string>

LV_FONT_DECLARE(dps_font_16)
LV_FONT_DECLARE(dps_latin_20)
namespace dps {
namespace {
using namespace display;
using Obj = lv_obj_t*;
using Font = const lv_font_t*;
constexpr unsigned bg = 0x080f17, panel = 0x101c28, line = 0x263c50, button = 0x1e3348;
constexpr unsigned white = 0xedf3ff, muted = 0x99aec5, mint = 0x51dccc, purple = 0xb69aff, gold = 0xffbf69,
                   red = 0xff8185;
// DPS-150 channel colors are independent of buttons and warning states.
constexpr unsigned colors[] = {gold, mint, purple};
constexpr int spans[] = {5, 15, 30, 60};
constexpr uint8_t regs[] = {Voltage, Current, Ovp, Ocp};
const char* fieldName(int index) {
  const char* names[] = {UI(voltage), UI(currentLimit), "OVP", "OCP"};
  return names[index];
}
constexpr const char* units[] = {"V", "A", "W"};
constexpr int digits[] = {2, 3, 2};
constexpr int steps[] = {10, 1, 10, 1};
Obj usbBadge, usbDetail, usbCounts, usbModel, releaseKey, pcKey, pcHint;
bool rebuild = false;
Obj c6Summary, c6Headline, c6Hint, c6Progress, c6Install, c6Close, c6Versions;
bool firmwareVisible = false;
Obj root, subtitle, batt, wifi, values[3], bars[3], fields[4], fieldText[4], output, on, off, rate;
Obj timeButtons[4], hold, canvas, axes[3][5], times[5], data[4], details, notice, empty;
Obj overlay = nullptr, entry, warning, modalOff, ssid = nullptr, password = nullptr;
Obj slider = nullptr, sliderMax, apply;
size_t plotted = 0;
Sample* history;
uint16_t* pixels;
State current, editing;
int span = 1, field = -1;
bool frozen = false, replace = true;
uint32_t drawnSeq = 0, lastSession = 0;
std::string input;
Obj memoryKey, programKey;
// Local drafts never submit to USB. Only the explicit action buttons below
// hand a complete pair or a bounded voltage program to the controller.
enum class Tool { None, Memory, Program };
Tool tool = Tool::None;
int slotIndex = 0, draftField = -1;
Preset draft;
Program wave{0, 1000, 100};
VoltageScript selectedScript;
int scriptIndex = 0;
uint32_t selectedRevision = 0;
bool scriptPage = false;
std::string scriptName;
Obj primary, recall, info, frequency, freqLabel;
void edit(int which, int initial = -1);

void color(Obj o, unsigned c) { lv_obj_set_style_text_color(o, lv_color_hex(c), 0); }
void fill(Obj o, unsigned c) { lv_obj_set_style_bg_color(o, lv_color_hex(c), 0); }
void text(Obj o, const char* s) {
  if (strcmp(lv_label_get_text(o), s)) lv_label_set_text(o, s);
}
Obj box(Obj parent, int x, int y, int w, int h, unsigned c, int radius = 14, bool border = false) {
  Obj o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_scrollable(o, false);
  lv_obj_set_style_radius(o, radius, 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  fill(o, c);
  if (border) {
    lv_obj_set_style_border_width(o, 1, 0);
    lv_obj_set_style_border_color(o, lv_color_hex(line), 0);
  }
  return o;
}
Obj label(Obj parent, int x, int y, const char* s, unsigned c = white, Font f = &dps_font_16) {
  auto o = lv_label_create(parent);
  // LVGL ships an ASCII subset. Keep its metrics, kerning and icons, and
  // resolve German characters from Montserrat Medium at the same size.
  static const lv_font_t latin20 = [] {
    auto font = lv_font_montserrat_20;
    font.fallback = &dps_latin_20;
    return font;
  }();
  lv_obj_set_style_text_font(o, f == &lv_font_montserrat_20 ? &latin20 : f, 0);
  color(o, c);
  lv_label_set_text(o, s);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_clickable(o, false);
  return o;
}
#include "Branding.inc"
void action(lv_event_t*);
void bind(Obj o, int id) {
  lv_obj_set_clickable(o, true);
  lv_obj_set_style_bg_opa(o, LV_OPA_70, LV_STATE_PRESSED);
  lv_obj_set_style_opa(o, LV_OPA_50, LV_STATE_DISABLED);
  lv_obj_add_event_cb(o, action, LV_EVENT_CLICKED, reinterpret_cast<void*>(intptr_t(id)));
}
Obj key(Obj parent, int x, int y, int w, int h, const char* s, int id, unsigned c = button,
        unsigned ink = white, Font font = &lv_font_montserrat_20) {
  auto o = box(parent, x, y, w, h, c, 12);
  lv_obj_center(label(o, 0, 0, s, ink, font));
  bind(o, id);
  return o;
}
Obj caption(Obj o) { return lv_obj_get_child(o, 0); }
void enable(Obj o, bool enabled) { lv_obj_set_state(o, LV_STATE_DISABLED, !enabled); }
namespace radioUi {
void close();
}
void closeModal() {
  firmwareVisible = false;
  radioUi::close();
  lv_obj_delete_async(overlay);
  overlay = ssid = password = slider = nullptr;
  tool = Tool::None;
  draftField = -1;
  field = -1;
}
Obj modal(int y, int h, const char* title) {
  overlay = box(root, 0, 0, width, height, 0x020608, 0);
  lv_obj_set_style_bg_opa(overlay, LV_OPA_80, 0);
  modalOff = key(overlay, 510, 32, 194, 72, (std::string(LV_SYMBOL_STOP) + UI(off)).c_str(), 96, 0x552a34,
                 red, &lv_font_montserrat_24);
  enable(modalOff, current.allows({Output, 0}));
  auto p = box(overlay, 66, y, 588, h, panel, 22, true);
  label(p, 28, 30, title, mint, &lv_font_montserrat_28);
  key(p, 496, 16, 68, 60, LV_SYMBOL_CLOSE, 99);
  return p;
}
#include "WifiPanel.inc"
#include "Settings.inc"
#include "Programs.inc"
std::string formatted(int value) {
  char buf[32];
  snprintf(buf, sizeof(buf), "%.*f", field % 2 ? 3 : 2, value / 1000.);
  return buf;
}
int typed() {
  if (input.empty() || input == ".") return -1;
  return int(std::lround(std::strtod(input.c_str(), nullptr) * 1000.));
}
void updateEntry() {
  auto reg = regs[field];
  text(entry, (input + " " + units[field % 2]).c_str());
  char hint[96];
  const int value = typed();
  const int limit = current.limit(reg);
  bool valid = current.session == editing.session && current.allows({reg, value});
  enable(apply, valid && !current.busy);
  const char* status = valid ? UI(valid) : UI(invalid);
  if (slider) {
    // One slider unit is one allowed step, in integer mV or mA.
    int ticks = limit / steps[field];
    if (lv_slider_get_max_value(slider) != std::max(1, ticks))
      lv_slider_set_range(slider, 0, std::max(1, ticks));
    enable(slider, current.online && ticks > 0);
    lv_slider_set_value(slider, std::clamp(value / steps[field], 0, ticks), LV_ANIM_OFF);
    text(sliderMax, (formatted(limit) + " " + units[field]).c_str());
    snprintf(hint, sizeof(hint), UI(step), status, formatted(steps[field]).c_str(), units[field]);
  } else {
    snprintf(hint, sizeof(hint), "%s   |   Max. %s %s", status, formatted(limit).c_str(), units[field % 2]);
  }
  text(warning, hint);
  color(warning, valid ? muted : red);
}
void slide(lv_event_t*) {
  input = formatted(lv_slider_get_value(slider) * steps[field]);
  replace = true;
  updateEntry();
}
void edit(int which, int initial) {
  editing = current;
  field = which;
  const int extra = field < 2 ? 96 : 0;
  auto p = modal(extra ? 120 : 145, 946 + extra, fieldName(field));
  input = formatted(initial >= 0 ? initial : current.value(regs[field]));
  replace = true;
  entry = label(p, 30, 104, "", white, &lv_font_montserrat_48);
  warning = label(p, 30, 178, "", muted);
  if (extra) {
    slider = lv_slider_create(p);
    lv_obj_set_pos(slider, 48, 242);
    lv_obj_set_size(slider, 490, 14);
    lv_obj_set_ext_click_area(slider, 26);
    lv_obj_set_style_bg_color(slider, lv_color_hex(line), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(slider, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(slider, lv_color_hex(colors[field]), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(slider, lv_color_hex(colors[field]), LV_PART_KNOB);
    lv_obj_set_style_pad_all(slider, 14, LV_PART_KNOB);
    lv_obj_add_event_cb(slider, slide, LV_EVENT_VALUE_CHANGED, nullptr);
    label(p, 28, 282, field == 0 ? "0 V" : "0 A", muted);
    sliderMax = label(p, 358, 282, "", muted);
    lv_obj_set_width(sliderMax, 200);
    lv_obj_set_style_text_align(sliderMax, LV_TEXT_ALIGN_RIGHT, 0);
  }
  const char* keys[] = {"7", "8", "9", "4", "5", "6", "1", "2", "3", ".", "0", LV_SYMBOL_BACKSPACE};
  for (int j = 0; j < 12; ++j)
    key(p, 26 + j % 3 * 182, 234 + extra + j / 3 * 105, 170, 93, keys[j], 40 + j, button, white,
        &lv_font_montserrat_32);
  const char* fine[] = {"- 0.1", "- 0.01", "+ 0.01", "+ 0.1"};
  const char* small[] = {"- 0.1", "- 0.001", "+ 0.001", "+ 0.1"};
  for (int j = 0; j < 4; ++j)
    key(p, 26 + 136 * j, 666 + extra, 126, 76, (field % 2 ? small : fine)[j], 60 + j);
  apply = key(p, 26, 776 + extra, 534, 84, initial >= 0 ? UI(next) : UI(set), 64, mint, bg,
              &lv_font_montserrat_24);
  label(p, 28, 886 + extra, initial >= 0 ? UI(draft) : UI(immediate), gold);
  updateEntry();
}
void typeKey(int id) {
  if (id == 64) {
    if (draftField >= 0) {
      auto page = tool;
      if (page == Tool::Memory)
        (draftField ? draft.ma : draft.mv) = typed();
      else
        (draftField ? wave.high : wave.low) = typed();
      closeModal();
      showTool(page);
      return;
    }
    if (device.submit({regs[field], typed()}, editing.session))
      closeModal();
    else {
      text(warning, UI(rejected));
      color(warning, red);
    }
    return;
  }
  if (id >= 60) {
    const int delta[] = {-100, -steps[field], steps[field], 100};
    input = formatted(std::clamp(typed() + delta[id - 60], 0, current.limit(regs[field])));
    replace = true;
  } else {
    if (replace && id != 51) input.clear();
    replace = false;
    char c = "789456123.0X"[id - 40];
    auto dot = input.find('.');
    if (c == 'X') {
      if (!input.empty()) input.pop_back();
    } else if (c == '.') {
      if (dot == std::string::npos) input += input.empty() ? "0." : ".";
    } else if (dot == std::string::npos ? input.size() < 2 : input.size() - dot <= size_t(field % 2 ? 3 : 2))
      input += c;
  }
  updateEntry();
}
void graph(size_t n, uint32_t end = 0);
void action(lv_event_t* e) {
  int id = int(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
  if (id == 146 || id == 147) {
    wave.playback = id == 146 ? Playback::Once : Playback::Repeat;
    closeModal();
    showTool(Tool::Program);
  } else if (id >= 148 && id <= 161) {
    closeModal();
    selectScript(id == 148 ? 0 : id == 149 ? 6 : id - 150);
  } else if (id == 134) {
    device.setBridge(!current.pcControl(), current.session);
  } else if (id == 132 || id == 133) {
    if (german != (id == 133) && saveLanguage(id == 133)) {
      german = !german;
      rebuild = true;
    }
  } else if (id == 130)
    showFirmware();
  else if (id == 131) {
    if (!c6::request()) text(c6Headline, UI(restartFailed));
  } else if (id >= 120)
    radioUi::action(id);
  else if (id >= 100)
    toolAction(id);
  else if (id == 99 && draftField >= 0) {
    auto page = tool;
    closeModal();
    showTool(page);
  } else if (id == 99)
    closeModal();
  else if (id == 98) {
    device.pause(!current.paused);
    closeModal();
  } else if (id == 97)
    settings();
  else if (id == 96) {
    device.submit({Output, 0}, current.session);
    if (!firmwareVisible) closeModal();
  } else if (id >= 40)
    typeKey(id);
  else if (id == 30) {
    frozen = !frozen;
    text(caption(hold), frozen ? LV_SYMBOL_PLAY : LV_SYMBOL_PAUSE);
    fill(hold, frozen ? gold : button);
    color(caption(hold), frozen ? bg : white);
    if (!frozen) drawnSeq = 0;
  } else if (id >= 20) {
    span = id - 20;
    graph(plotted, plotted ? history[plotted - 1].ms : 0);
    for (int j = 0; j < 4; ++j) {
      fill(timeButtons[j], j == span ? mint : button);
      color(caption(timeButtons[j]), j == span ? bg : white);
    }
  } else if (id == 11)
    device.submit({Output, 0}, current.session);
  else if (id == 10) {
    editing = current;
    auto p = modal(382, 420, UI(enableTitle));
    char s[80];
    snprintf(s, sizeof(s), "%.2f V    /    %.3f A", current.mv / 1000., current.ma / 1000.);
    label(p, 28, 125, s, white, &lv_font_montserrat_40);
    warning = label(p, 28, 215, UI(confirm), muted);
    key(p, 28, 296, 530, 90, UI(enable), 12, mint, bg);
  } else if (id == 12) {
    auto s = device.snapshot();
    if (s.mv == editing.mv && s.ma == editing.ma &&
        device.submit({Output, 1}, editing.session, editing.mv, editing.ma))
      closeModal();
    else {
      text(warning, UI(changed));
      color(warning, red);
    }
  } else
    edit(id);
}

float measurement(const Sample& s, int j) { return j == 0 ? s.v : j == 1 ? s.i : s.w; }
void graph(size_t n, uint32_t end) {
  plotted = n;
  constexpr int w = plotWidth, h = laneHeight;
  const uint32_t range = spans[span] * 1000;
  size_t first = 0;
  while (first < n && end - history[first].ms > range) ++first;
  auto rgb = [](unsigned c) { return lv_color_to_u16(lv_color_hex(c)); };
  // Clear the union of the previous and current trace bounds. Flat traces
  // only touch a few scanlines, including the two-pixel stroke.
  static int oldMin[3]{}, oldMax[3]{h - 1, h - 1, h - 1};
  static float scale[3]{};
  static int lastSpan = -1;
  for (int j = 0; j < 3; ++j) {
    float high = 0, low = first < n ? measurement(history[first], j) : 0;
    for (size_t k = first; k < n; ++k) {
      auto value = measurement(history[k], j);
      high = std::max(high, value);
      low = std::min(low, value);
    }
    float peak = std::max(high, j == 1 ? .001f : .01f);
    // Hysteresis prevents noise near a rounding boundary from pumping the axis.
    if (!n || span != lastSpan || peak > scale[j] * .96f || peak < scale[j] * .72f) {
      float unit = std::pow(10.f, std::floor(std::log10(peak)) - 1);
      const float top = 4 * std::ceil(peak * 1.1f / (4 * unit)) * unit;
      const bool changed = !n || top != scale[j] || span != lastSpan;
      scale[j] = n ? top : 0;
      if (changed) {
        const bool milli = top < .1f;
        for (int tick = 1; tick <= 4; ++tick) {
          char t[28];
          snprintf(t, sizeof(t), "%.4g%s%s", top * (milli ? 250.f : .25f) * tick,
                   tick == 4 ? (milli ? " m" : " ") : "", tick == 4 ? units[j] : "");
          text(axes[j][tick], n ? t : tick == 4 ? units[j] : "");
        }
      }
    }
    const float factor = n ? (h - 6) / scale[j] : 0;
    auto row = [&](float value) { return h - 3 - std::clamp(int(value * factor), 0, h - 6); };
    int top = row(high), bottom = row(low) + 1;
    int y1 = n ? std::min(oldMin[j], top) : 0;
    int y2 = n ? std::max(oldMax[j], bottom) : h - 1;
    oldMin[j] = top;
    oldMax[j] = bottom;
    auto* lane = pixels + j * h * w;
    for (int y = y1; y <= y2; ++y) {
      auto* lineStart = lane + y * w;
      const bool grid = y >= 3 && (y - 3) % ((h - 6) / 4) == 0;
      std::fill_n(lineStart, w, rgb(grid ? line : 0x0b1621));
      for (int x = w / 8; x < w - 1; x += w / 8) lineStart[x] = rgb(0x1b2c3c);
      lineStart[0] = lineStart[w - 1] = rgb(0x52718a);
    }
    int x0 = 0, y0 = 0;
    const auto ink = rgb(colors[j]);
    for (size_t k = first; k < n; ++k) {
      int x = w - 3 - int((end - history[k].ms) * (w - 4) / range);
      int y = row(measurement(history[k], j));
      if (k == first || history[k].ms - history[k - 1].ms > 1000) {
        x0 = x;
        y0 = y;
      }
      int length = std::max({1, x - x0, std::abs(y - y0)});
      for (int m = 0; m <= length; ++m) {
        auto* dot = lane + (y0 + (y - y0) * m / length) * w + x0 + (x - x0) * m / length;
        dot[0] = dot[1] = dot[w] = ink;
      }
      x0 = x;
      y0 = y;
    }
    lv_area_t dirty;
    lv_obj_get_coords(canvas, &dirty);
    dirty.y1 += j * h + y1;
    dirty.y2 = dirty.y1 + y2 - y1;
    if (n) lv_obj_invalidate_area(canvas, &dirty);
  }
  if (!n) lv_obj_invalidate(canvas);
  if (n && span == lastSpan) return;
  lastSpan = span;
  for (int j = 0; j < 5; ++j) {
    char t[20];
    snprintf(t, sizeof(t), "%g s", (j - 4) * spans[span] / 4.);
    text(times[j], t);
  }
}
}  // namespace
void showSplash() {
  splash = box(lv_layer_top(), 0, 0, width, height, bg, 0);
  lv_obj_set_clickable(splash, true);
  constexpr int cx = width / 2, cy = 480;
  // A faint scope grid behind the mark, with small divisions on the horizontal axis.
  for (int i = -5; i <= 5; ++i) box(splash, cx + i * 48, cy - 192, 1, 385, i ? panel : 0x192b3b, 0);
  for (int i = -3; i <= 3; ++i) box(splash, cx - 288, cy + i * 48, 577, 1, i ? panel : line, 0);
  for (int i = -12; i <= 12; ++i) {
    int tick = i % 2 ? 3 : 6;
    box(splash, cx + i * 24, cy - tick, 1, 2 * tick + 1, line, 0);
  }
  logo<8>(splash, cx - 21 * 8, cy - 19 * 8);
  auto title = label(splash, 0, 0, "DPS 150", white, &lv_font_montserrat_48);
  lv_obj_set_style_text_letter_space(title, 2, 0);
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 704);
  auto hardware = label(splash, 0, 0, "M5STACK TAB5", muted, &lv_font_montserrat_16);
  lv_obj_set_style_text_letter_space(hardware, 5, 0);
  lv_obj_align(hardware, LV_ALIGN_TOP_MID, 0, 784);
  auto track = box(splash, cx - trackWidth / 2, 902, trackWidth, 8, button, 4);
  startupBar = box(track, 0, 0, 12, 8, mint, 4);
  lv_refr_now(nullptr);
  splashStart = lv_tick_get();
  finishStart = 0;
}

void initUi(Sample* scratch) {
  history = scratch;
  root = lv_screen_active();
  lv_obj_set_scrollable(root, false);
  fill(root, bg);
  logo<1>(root, 16, 21);
  label(root, 70, 21, "DPS 150", white, &lv_font_montserrat_32);
  subtitle = label(root, 18, 75, UI(waitDps), muted);
  batt = label(root, 328, 31, "", muted, &lv_font_montserrat_20);
  lv_obj_set_width(batt, 112);
  lv_obj_set_style_text_align(batt, LV_TEXT_ALIGN_RIGHT, 0);
  usbBadge = key(root, 464, 16, 72, 56, LV_SYMBOL_USB, 97, button, muted, &lv_font_montserrat_24);
  wifi = key(root, 548, 16, 72, 56, LV_SYMBOL_WIFI, 120, button, muted, &lv_font_montserrat_24);
  key(root, 632, 16, 72, 56, LV_SYMBOL_SETTINGS, 97, button, white, &lv_font_montserrat_24);
  const char* titles[] = {UI(voltage), UI(current), UI(power)};
  for (int j = 0; j < 3; ++j) {
    auto o = box(root, 16 + 233 * j, 108, 222, 146, panel, 16, true);
    label(o, 14, 13, titles[j], colors[j], &lv_font_montserrat_20);
    label(o, 180, 13, units[j], colors[j], &lv_font_montserrat_20);
    values[j] = label(o, 12, 48, "--", colors[j], &lv_font_montserrat_48);
    box(o, 14, 118, 192, 8, button, 4);
    bars[j] = box(o, 14, 118, 1, 8, colors[j], 4);
  }
  for (int j = 0; j < 4; ++j) {
    auto o = fields[j] = box(root, 16 + (j < 2 ? 350 : 175) * (j % 2), j < 2 ? 270 : 1043, j < 2 ? 338 : 163,
                             j < 2 ? 96 : 79, button, 14);
    label(o, 16, 10, j == 0 ? UI(setVoltage) : fieldName(j), muted);
    fieldText[j] =
        label(o, 16, 37, "--", colors[j % 2], j < 2 ? &lv_font_montserrat_32 : &lv_font_montserrat_24);
    if (j < 2) label(o, 287, 36, LV_SYMBOL_EDIT, white, &lv_font_montserrat_24);
    bind(o, j);
  }
  memoryKey = key(root, 366, 1043, 163, 79, UI(memory), 114, button, white);
  programKey = key(root, 541, 1043, 163, 79, "Prog.", 115, button, mint);
  output = label(root, 18, 406, UI(unknownOutput), white, &lv_font_montserrat_24);
  on = key(root, 344, 384, 172, 72, (std::string(LV_SYMBOL_POWER) + UI(on)).c_str(), 10, mint, bg,
           &lv_font_montserrat_24);
  off = key(root, 532, 384, 172, 72, (std::string(LV_SYMBOL_STOP) + UI(off)).c_str(), 11, 0x552a34, red,
            &lv_font_montserrat_24);
  notice = label(root, 18, 469, "", gold);
  label(root, 16, 518, UI(history), white, &lv_font_montserrat_24);
  rate = label(root, 136, 522, "", muted);
  const char* labels[] = {"5 s", "15 s", "30 s", "60 s"};
  for (int j = 0; j < 4; ++j)
    timeButtons[j] = key(root, 260 + 91 * j, 506, 81, 54, labels[j], 20 + j, j == span ? mint : button,
                         j == span ? bg : white);
  hold = key(root, 628, 506, 76, 54, LV_SYMBOL_PAUSE, 30);
  canvas = lv_canvas_create(root);
  static auto* buf = lv_draw_buf_create(plotWidth, plotHeight, LV_COLOR_FORMAT_RGB565, LV_STRIDE_AUTO);
  pixels = reinterpret_cast<uint16_t*>(buf->data);
  lv_canvas_set_draw_buf(canvas, buf);
  lv_obj_set_pos(canvas, 96, 580);
  for (int j = 0; j < 3; ++j) {
    for (int tick = 0; tick <= 4; ++tick) {
      const int y = laneHeight - 3 - tick * (laneHeight - 6) / 4;
      auto axis = axes[j][tick] =
          label(root, 6, 580 + laneHeight * j + std::clamp(y - 8, 0, laneHeight - 18), tick ? "" : "0",
                tick == 4 ? colors[j] : muted, &lv_font_montserrat_14);
      lv_obj_set_width(axis, 82);
      lv_obj_set_style_text_align(axis, LV_TEXT_ALIGN_RIGHT, 0);
    }
  }
  for (int j = 0; j < 5; ++j) {
    auto t = times[j] = label(root, 56 + plotWidth * j / 4, 1002, "", muted);
    lv_obj_set_width(t, j == 4 ? 40 : 80);
    lv_obj_set_style_text_align(t, j == 4 ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_CENTER, 0);
  }
  graph(0);
  empty = label(root, 250, 768, UI(noData), muted, &lv_font_montserrat_20);
  auto stats = box(root, 16, 1138, 688, 89, panel, 14, true);
  const char* desc[] = {UI(input), UI(temperature), UI(charge), UI(energy)};
  for (int j = 0; j < 4; ++j) {
    label(stats, 16 + 170 * j, 11, desc[j], muted);
    data[j] = label(stats, 16 + 170 * j, 43, "--", white, &lv_font_montserrat_20);
  }
  details = label(root, 17, 1242, "", muted);
  label(root, 616, 1242, "DPS 150", mint);
}

void refreshUi(uint32_t now, int battery) {
  static uint32_t last = uint32_t(-100);
  if (now - last < 30) return;
  last = now - (now - last) % 30;
  if (rebuild) {
    rebuild = false;
    overlay = ssid = password = nullptr;
    lv_obj_clean(root);
    drawnSeq = plotted = 0;
    frozen = false;
    initUi(history);
    settings();
  }
  const auto next = device.snapshot();
  auto fw = c6::monitor.snapshot();
  if (splash && booting(next, fw)) return;
  const bool refreshEntry = field >= 0 && (next.online != current.online || next.busy != current.busy ||
                                           next.limit(regs[field]) != current.limit(regs[field]));
  current = next;
  auto& s = current;
  if (s.session != lastSession) {
    lastSession = s.session;
    if (overlay && !ssid && !radioUi::active && !firmwareVisible) closeModal();
    drawnSeq = 0;
    frozen = false;
    text(caption(hold), LV_SYMBOL_PAUSE);
    fill(hold, button);
    color(caption(hold), white);
    graph(0);
    lv_obj_set_hidden(empty, false);
  }
  char buf[128];
  auto net = network.snapshot();
  if (fw.updating() && !firmwareVisible) showFirmware();
  if (overlay) {
    if (firmwareVisible) updateFirmware(fw, net.busy);
    radioUi::tick(net, now);
    enable(modalOff, s.allows({Output, 0}));
    if (refreshEntry) updateEntry();
    updateTool();
    if (ssid) {
      if (fw.version.known())
        snprintf(buf, sizeof(buf), UI(c6Summary), (unsigned long)fw.version.major,
                 (unsigned long)fw.version.minor, (unsigned long)fw.version.patch, c6::target);
      else
        snprintf(buf, sizeof(buf), UI(c6Unknown), c6::target);
      text(c6Summary, buf);
      enable(releaseKey, !s.pcControl());
      enable(pcKey, s.bridge == Bridge::Ready || (!s.busy && s.online && !fw.updating()));
      text(caption(pcKey), s.pcControl() ? UI(pcOn) : UI(pcOff));
      if (s.pcControl() != lv_obj_has_state(pcKey, LV_STATE_CHECKED)) {
        lv_obj_set_state(pcKey, LV_STATE_CHECKED, s.pcControl());
        fill(pcKey, s.pcControl() ? mint : button);
        color(caption(pcKey), s.pcControl() ? bg : white);
      }
      text(pcHint, s.pcControl() ? UI(pcActive)
                   : !s.online   ? UI(connectFirst)
                   : s.busy      ? UI(waitCommand)
                                 : UI(pcWarning));
      text(ssid, translate(net.message));
      snprintf(buf, sizeof(buf), "AP    %s%s\nClient    %s%s", net.apIp[0] ? "http://" : "",
               net.apIp[0] ? net.apIp : "--", net.staIp[0] ? "http://" : "", net.staIp[0] ? net.staIp : "--");
      text(password, buf);
      snprintf(buf, sizeof(buf), "%s   /   %04X:%04X   IF %u   /   Code %d", translate(s.usbLabel()),
               s.usb.vid, s.usb.pid, s.usb.interface, s.usb.error);
      text(usbDetail, buf);
      snprintf(buf, sizeof(buf), UI(packets), (unsigned long)s.received, (unsigned long)s.frames,
               (unsigned long)s.errors);
      text(usbCounts, buf);
      snprintf(buf, sizeof(buf), "%s\n%.20s   HW %.12s   FW %.12s", translate(s.connection()), s.model,
               s.hardware, s.firmware);
      text(usbModel, buf);
    }
  }
  if (battery >= 0)
    snprintf(buf, sizeof(buf), "%s  %d%%",
             battery > 75   ? LV_SYMBOL_BATTERY_FULL
             : battery > 50 ? LV_SYMBOL_BATTERY_3
             : battery > 25 ? LV_SYMBOL_BATTERY_2
                            : LV_SYMBOL_BATTERY_1,
             battery);
  else
    snprintf(buf, sizeof(buf), LV_SYMBOL_BATTERY_EMPTY "  --%%");
  text(batt, buf);
  color(caption(wifi), net.ready ? mint : net.busy ? gold : muted);
  color(caption(usbBadge), s.pcControl()    ? purple
                           : s.paused       ? muted
                           : s.usb.failed() ? red
                           : s.online       ? mint
                           : s.usb.address  ? gold
                                            : muted);
  const bool visible = s.showValues();
  if (s.pcControl() && s.online)
    snprintf(buf, sizeof(buf), UI(protection), "USB-C / PC",
             !s.output ? "--"
             : s.mode  ? "CV"
                       : "CC",
             translate(s.fault()));
  else if (s.pcControl())
    snprintf(buf, sizeof(buf), "USB-C   /   %s", translate(s.connection()));
  else if (s.online)
    snprintf(buf, sizeof(buf), UI(protection), s.model,
             !s.output ? "--"
             : s.mode  ? "CV"
                       : "CC",
             translate(s.fault()));
  else if (s.usb.address)
    snprintf(buf, sizeof(buf), "%04X:%04X   /   %s", s.usb.vid, s.usb.pid, translate(s.connection()));
  else
    snprintf(buf, sizeof(buf), "%s", translate(s.connection()));
  text(subtitle, buf);
  color(subtitle, (s.online && s.protection) || s.usb.failed() ? red : muted);
  for (int j = 0; j < 3; ++j) {
    float v = measurement(s.live, j);
    snprintf(buf, sizeof(buf), "%.*f", digits[j], v);
    text(values[j], visible ? buf : "--");
    float limit = j == 0 ? s.limit(Voltage) / 1000.f : j == 1 ? s.limit(Current) / 1000.f : 150.f;
    float part = visible && limit > 0 ? std::clamp(v / limit, 0.f, 1.f) : 0.f;
    lv_obj_set_width(bars[j], int(192 * part));
  }
  for (int j = 0; j < 4; ++j) {
    snprintf(buf, sizeof(buf), "%.*f %s", digits[j % 2], s.value(regs[j]) / 1000., units[j % 2]);
    text(fieldText[j], visible ? buf : "--");
    enable(fields[j], s.online && !s.busy);
  }
  text(output, !visible ? UI(unknownOutput) : s.output ? UI(outputOn) : UI(outputOff));
  color(output, !s.online ? muted : s.output ? mint : white);
  enable(on, !s.busy && !s.output && s.allows({Output, 1}));
  enable(off, s.allows({Output, 0}));
  enable(memoryKey, s.online && !s.busy);
  enable(programKey, s.running || !s.busy);
  text(caption(programKey), s.running ? UI(stop) : "Prog.");
  color(caption(programKey), s.running ? red : mint);
  text(notice, s.paused                              ? UI(reconnect)
               : s.message[0]                        ? translate(s.message)
               : !s.online                           ? UI(outputUnknown)
               : s.protection                        ? UI(protectedOutput)
               : !s.output && !s.allows({Output, 1}) ? UI(checkLimits)
               : s.output                            ? (s.mode ? UI(cv) : UI(cc))
                                                     : "");
  if (s.waitingPin >= 0) {
    snprintf(buf, sizeof(buf), "%s   /   G%d", UI(waitTrigger), s.waitingPin);
    text(notice, buf);
  }
  snprintf(buf, sizeof(buf), "%.1f Hz", s.hz);
  text(rate, frozen ? "Pause" : visible ? buf : "-- Hz");
  if (!frozen && !overlay && s.seq && (drawnSeq != s.seq || now - s.live.ms < 300)) {
    if (drawnSeq != s.seq) {
      State captured;
      plotted = device.copy(history, History, 0, captured);
      drawnSeq = captured.seq;
      lv_obj_set_hidden(empty, plotted != 0);
    }
    // A CDC callback can timestamp a sample just after this loop read millis().
    if (plotted) graph(plotted, int32_t(now - history[plotted - 1].ms) < 0 ? history[plotted - 1].ms : now);
  }
  float readings[] = {s.input, s.temp, s.ah, s.wh};
  const char* formats[] = {"%.2f V", "%.1f °C", "%.4f Ah", "%.4f Wh"};
  for (int j = 0; j < 4; ++j) {
    snprintf(buf, sizeof(buf), formats[j], readings[j]);
    text(data[j], visible ? buf : "--");
  }
  if (visible)
    snprintf(buf, sizeof(buf), "Max. %.2f V   /   %.3f A        HW %.14s    FW %.14s",
             s.limit(Voltage) / 1000., s.limit(Current) / 1000., s.hardware, s.firmware);
  else
    snprintf(buf, sizeof(buf), UI(webHint));
  text(details, buf);
}
}  // namespace dps
