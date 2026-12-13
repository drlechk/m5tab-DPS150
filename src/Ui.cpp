#include "App.h"
#include "Language.h"
#include "C6Firmware.h"
#include "WifiQrScanner.h"
#include "DisplayLayout.h"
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
namespace radioUi { void close(); }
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
  modalOff =
      key(overlay, 510, 32, 194, 72, (std::string(LV_SYMBOL_STOP) + UI(off)).c_str(), 96, 0x552a34, red, &lv_font_montserrat_24);
  enable(modalOff, current.allows({Output, 0}));
  auto p = box(overlay, 66, y, 588, h, panel, 22, true);
  label(p, 28, 30, title, mint, &lv_font_montserrat_28);
  key(p, 496, 16, 68, 60, LV_SYMBOL_CLOSE, 99);
  return p;
}
#include "WifiPanel.inc"
void settings() {
  auto p = modal(116, 1112, "DPS 150   /   System");
  label(p, 28, 122, UI(language), muted);
  key(p, 184, 96, 180, 66, "English", 132, german ? button : mint, german ? white : bg);
  key(p, 378, 96, 180, 66, "Deutsch", 133, german ? mint : button, german ? bg : white);
  ssid = label(p, 28, 194, "", mint);
  password = label(p, 28, 232, "", white);
  lv_obj_set_width(password, 532);
  key(p, 28, 302, 530, 70, UI(wifiSetup), 120);
  box(p, 28, 396, 530, 1, line, 0);
  label(p, 28, 420, UI(usbConfig), white, &lv_font_montserrat_20);
  usbDetail = label(p, 28, 462, "", white);
  usbCounts = label(p, 28, 498, "", muted);
  usbModel = label(p, 28, 534, "", muted);
  for (auto o : {usbDetail, usbCounts, usbModel}) lv_obj_set_width(o, 532);
  label(p, 28, 602, UI(releaseWarning), gold);
  releaseKey = key(p, 28, 644, 530, 68, current.paused ? UI(connect) : UI(release), 98);
  pcKey = key(p, 28, 732, 530, 72, "", 134);
  pcHint = label(p, 28, 824, "", gold);
  lv_obj_set_width(pcHint, 530);
  box(p, 28, 906, 530, 1, line, 0);
  c6Summary = label(p, 28, 936, "", mint);
  key(p, 28, 988, 530, 78, UI(c6Firmware), 130);
}
void showFirmware() {
  if (overlay) closeModal();
  auto p = modal(284, 700, UI(c6Wifi));
  firmwareVisible = true;
  c6Close = lv_obj_get_child(p, 1);
  c6Versions = label(p, 28, 120, "", white, &lv_font_montserrat_24);
  c6Headline = label(p, 28, 258, "", mint, &dps_font_16);
  auto track = box(p, 28, 330, 530, 14, line, 7);
  c6Progress = box(track, 0, 0, 1, 14, mint, 7);
  c6Hint = label(p, 28, 396, "", gold);
  lv_obj_set_width(c6Hint, 530);
  c6Install = key(p, 28, 560, 530, 90, UI(install), 131, mint, bg);
}
void updateFirmware(const c6::Status& fw, bool networkBusy) {
  using c6::Stage;
  char buf[128];
  if (fw.version.known())
    snprintf(buf, sizeof(buf), UI(versions), (unsigned long)fw.version.major,
             (unsigned long)fw.version.minor, (unsigned long)fw.version.patch, c6::target);
  else snprintf(buf, sizeof(buf), UI(unknownVersion), c6::target);
  text(c6Versions, buf);
  switch (fw.stage) {
    case Stage::Checking: text(c6Headline, UI(checking)); break;
    case Stage::Ready: text(c6Headline, UI(matches)); break;
    case Stage::Different: text(c6Headline, UI(mismatch)); break;
    case Stage::Unavailable: text(c6Headline, UI(unavailable)); break;
    case Stage::StorageError: text(c6Headline, UI(storageError)); break;
    case Stage::Error: text(c6Headline, *fw.error ? translate(fw.error) : UI(unconfirmed)); break;
    case Stage::Success: text(c6Headline, UI(installed)); break;
    case Stage::Restart: text(c6Headline, UI(restarting)); break;
    case Stage::Installing:
      snprintf(buf, sizeof(buf), UI(installing), fw.percent);
      text(c6Headline, buf);
      break;
  }
  const bool blocked = current.busy || (current.attached && current.output);
  lv_obj_set_hidden(c6Close, fw.updating());
  lv_obj_set_hidden(c6Install, fw.updating());
  enable(c6Install, !blocked && !networkBusy && !fw.updating() && fw.stage != Stage::Checking);
  lv_obj_set_width(c6Progress, fw.version.matches() && !fw.updating() ? 530 : std::max(1, int(fw.percent * 530 / 100)));
  text(c6Hint, fw.updating() ? UI(keepPower) :
               blocked ? UI(stopFirst) :
               networkBusy ? UI(waitWifi) :
               UI(flashWarning));
}
void updateTool() {

  if (tool == Tool::None || field >= 0) return;
  const auto& s = current;
  if (tool == Tool::Memory) {
    bool fits = s.fits(draft);
    bool same = s.presets[slotIndex] == draft;
    bool ok = fits && !s.output && !s.busy;
    bool safe = (!s.ovp || draft.mv <= s.ovp) && (!s.ocp || draft.ma <= s.ocp);
    enable(primary, ok && !same);
    enable(recall, ok && same && safe);
    text(info, !s.online ? UI(offline) : s.output ? UI(disableFirst) :
               !fits ? UI(outside) :
               !same ? UI(overwrite) :
               !safe ? UI(checkProtection) : UI(recallHint));
  } else {
    enable(primary, !s.busy && s.canRun(wave));
    text(info, !s.online ? UI(offline) :
               wave.low >= wave.high ? UI(rangeError) :
               !s.output ? UI(enableFirst) :
               !s.canRun(wave) ? UI(checkRange) :
               wave.shape == Shape::Fall ? UI(startsHigh) :
               UI(startsLow));
  }
}
void updateFrequency() {
  char b[80];
  if (wave.sweep()) snprintf(b, sizeof(b), UI(duration), 1000. / wave.mhz,
                              (wave.high - wave.low) * wave.mhz / 1e6 * (wave.shape == Shape::Fall ? -1 : 1));
  else snprintf(b, sizeof(b), UI(period), wave.mhz / 1000., 1000. / wave.mhz);
  text(freqLabel, b);
  lv_slider_set_value(frequency, wave.sweep() ? 51 - wave.mhz / 10 : wave.mhz / 10, LV_ANIM_OFF);
}
void showTool(Tool page) {
  tool = page;
  draftField = -1;
  bool memory = page == Tool::Memory;
  auto p = modal(memory ? 155 : 122, memory ? 970 : 1060, memory ? UI(memoryTitle) : UI(programTitle));
  char b[96];
  if (memory) {
    for (int j = 0; j < 6; ++j) {
      auto a = current.presets[j];
      snprintf(b, sizeof(b), "M%d\n%.2f V   %.3f A", j + 1, a.mv / 1000., a.ma / 1000.);
      if (a.mv < 0) snprintf(b, sizeof(b), "M%d\n--", j + 1);
      auto k = key(p, 26 + j % 2 * 274, 104 + j / 2 * 96, 260, 84, b, 100 + j,
                   j == slotIndex ? mint : button, j == slotIndex ? bg : white);
      lv_obj_set_style_text_align(caption(k), LV_TEXT_ALIGN_CENTER, 0);
    }
    snprintf(b, sizeof(b), UI(editSlot), slotIndex + 1);
    label(p, 28, 419, b, white, &lv_font_montserrat_20);
    key(p, 280, 399, 280, 60, UI(useCurrent), 106, button, white);
  } else {
    const char* shapes[] = {UI(sine), UI(triangle), UI(square), UI(rise), UI(fall), UI(steps)};
    for (int j = 0; j < int(Shape::Count); ++j) {
      bool selected = wave.shape == Shape(j);
      key(p, 26 + j % 3 * 182, 92 + j / 3 * 65, 170, 56, shapes[j], 140 + j,
          selected ? mint : button, selected ? bg : white, &dps_font_16);
    }
    static lv_point_precise_t curve[121];
    for (int j = 0; j <= 120; ++j)
      curve[j] = {lv_value_precise_t(j * 4), lv_value_precise_t(64 - 60 * wave.fraction(j / 120.f))};
    auto trace = lv_line_create(p);
    lv_line_set_points(trace, curve, 121);
    lv_obj_set_pos(trace, 54, 228);
    lv_obj_set_style_line_color(trace, lv_color_hex(colors[0]), 0);
    lv_obj_set_style_line_width(trace, 4, 0);
    freqLabel = label(p, 28, 308, "", white, &lv_font_montserrat_20);
    key(p, 26, 365, 72, 78, "-", 111);
    key(p, 488, 365, 72, 78, "+", 112);
    frequency = lv_slider_create(p);
    lv_obj_set_pos(frequency, 133, 397);
    lv_obj_set_size(frequency, 320, 14);
    lv_slider_set_range(frequency, 1, 50);
    lv_slider_set_orientation(frequency, LV_SLIDER_ORIENTATION_HORIZONTAL);
    lv_obj_set_ext_click_area(frequency, 24);
    lv_obj_set_style_bg_color(frequency, lv_color_hex(mint), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(frequency, lv_color_hex(mint), LV_PART_KNOB);
    lv_obj_set_style_pad_all(frequency, 14, LV_PART_KNOB);
    lv_obj_add_event_cb(frequency, [](lv_event_t*) {
      auto tick = lv_slider_get_value(frequency);
      wave.mhz = 10 * (wave.sweep() ? 51 - tick : tick);
      updateFrequency();
    }, LV_EVENT_VALUE_CHANGED, nullptr);
    updateFrequency();
  }
  for (int j = 0; j < 2; ++j) {
    bool amps = memory && j;
    int value = memory ? (j ? draft.ma : draft.mv) : (j ? wave.high : wave.low);
    int x = 26 + j * 274;
    label(p, x, 496, memory ? fieldName(j) : (j ? "Maximum" : "Minimum"), muted);
    snprintf(b, sizeof(b), "%.*f %s", amps ? 3 : 2, value / 1000., amps ? "A" : "V");
    key(p, x, 532, 260, 90, b, 107 + j, button, colors[amps ? 1 : 0], &lv_font_montserrat_28);
  }
  info = label(p, 28, 666, "", gold);
  lv_obj_set_width(info, 530);
  if (memory) {
    snprintf(b, sizeof(b), UI(saveSlot), slotIndex + 1);
    primary = key(p, 26, 764, 260, 84, b, 109, button, white);
    recall = key(p, 300, 764, 260, 84, UI(recall), 110, mint, bg, &dps_font_16);
    label(p, 28, 890, UI(discard), muted);
  } else {
    const bool once = wave.single();
    key(p, 26, 724, 260, 68, UI(oneCycle), 146, once ? mint : button, once ? bg : white);
    key(p, 300, 724, 260, 68, UI(periodic), 147, once ? button : mint, once ? white : bg);
    primary = key(p, 26, 825, 534, 84, UI(start), 113, mint, bg, &lv_font_montserrat_24);
    label(p, 28, 944, once ? UI(once) : UI(repeat), muted);
  }
  updateTool();
}
void selectSlot(int index) {
  slotIndex = index;
  draft = current.presets[index];
  if (draft.mv < 0) draft = {current.mv, current.ma};
  showTool(Tool::Memory);
}
void toolAction(int id) {
  if (id == 114) {
    selectSlot(slotIndex);
  } else if (id == 115) {
    if (current.running) device.stopProgram(current.session);
    else showTool(Tool::Program);
  } else if (id <= 105) {
    closeModal();
    selectSlot(id - 100);
  } else if (id == 106) {
    draft = {current.mv, current.ma};
    closeModal();
    showTool(Tool::Memory);
  } else if (id == 107 || id == 108) {
    int j = id - 107;
    int value = tool == Tool::Memory ? (j ? draft.ma : draft.mv) : (j ? wave.high : wave.low);
    auto page = tool;
    closeModal();
    tool = page;
    draftField = j;
    edit(tool == Tool::Memory ? j : 0, value);
  } else if (id == 111 || id == 112) {
    wave.mhz = std::clamp(wave.mhz + ((id == 111) != wave.sweep() ? -10 : 10), 10, 500);
    updateFrequency();
  } else {
    bool ok = id == 113 ? device.startProgram(current.session, wave)
                        : device.memory(current.session, slotIndex, draft, id == 109);
    if (ok) closeModal();
    else text(info, UI(changed));
  }
}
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
  for (int j = 0; j < 4; ++j) key(p, 26 + 136 * j, 666 + extra, 126, 76, (field % 2 ? small : fine)[j], 60 + j);
  apply = key(p, 26, 776 + extra, 534, 84, initial >= 0 ? UI(next) : UI(set), 64, mint, bg, &lv_font_montserrat_24);
  label(p, 28, 886 + extra, initial >= 0 ? UI(draft) : UI(immediate), gold);
  updateEntry();
}
void typeKey(int id) {
  if (id == 64) {
    if (draftField >= 0) {
      auto page = tool;
      if (page == Tool::Memory) (draftField ? draft.ma : draft.mv) = typed();
      else (draftField ? wave.high : wave.low) = typed();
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
  } else if (id >= 140 && id < 140 + int(Shape::Count)) {
    wave.shape = Shape(id - 140);
    closeModal();
    showTool(Tool::Program);
  } else if (id == 134) {
    device.setBridge(!current.pcControl(), current.session);
  } else if (id == 132 || id == 133) {
    if (german != (id == 133) && saveLanguage(id == 133)) {
      german = !german;
      rebuild = true;
    }
  } else if (id == 130) showFirmware();
  else if (id == 131) {
    if (!c6::request()) text(c6Headline, UI(restartFailed));
  } else if (id >= 120) radioUi::action(id);
  else if (id >= 100) toolAction(id);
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
void initUi(Sample* scratch) {
  history = scratch;
  root = lv_screen_active();
  lv_obj_set_scrollable(root, false);
  fill(root, bg);
  label(root, 16, 16, LV_SYMBOL_CHARGE "  DPS 150", mint, &lv_font_montserrat_32);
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
    auto o = fields[j] = box(root, 16 + (j < 2 ? 350 : 175) * (j % 2), j < 2 ? 270 : 1043,
                              j < 2 ? 338 : 163, j < 2 ? 96 : 79, button, 14);
    label(o, 16, 10,
          j == 0 ? UI(setVoltage) : fieldName(j),
          muted);
    fieldText[j] =
        label(o, 16, 37, "--", colors[j % 2], j < 2 ? &lv_font_montserrat_32 : &lv_font_montserrat_24);
    if (j < 2) label(o, 287, 36, LV_SYMBOL_EDIT, white, &lv_font_montserrat_24);
    bind(o, j);
  }
  memoryKey = key(root, 366, 1043, 163, 79, UI(memory), 114, button, white);
  programKey = key(root, 541, 1043, 163, 79, "Prog.", 115, button, mint);
  output = label(root, 18, 406, UI(unknownOutput), white, &lv_font_montserrat_24);
  on = key(root, 344, 384, 172, 72, (std::string(LV_SYMBOL_POWER) + UI(on)).c_str(), 10, mint, bg, &lv_font_montserrat_24);
  off = key(root, 532, 384, 172, 72, (std::string(LV_SYMBOL_STOP) + UI(off)).c_str(), 11, 0x552a34, red, &lv_font_montserrat_24);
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
      auto axis = axes[j][tick] = label(root, 6, 580 + laneHeight * j + std::clamp(y - 8, 0, laneHeight - 18),
                                       tick ? "" : "0", tick == 4 ? colors[j] : muted, &lv_font_montserrat_14);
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
  auto fw = c6::monitor.snapshot();
  if (fw.updating() && !firmwareVisible) showFirmware();
  if (overlay) {
    if (firmwareVisible) updateFirmware(fw, net.busy);
    radioUi::tick(net, now);
    enable(modalOff, s.allows({Output, 0}));
    if (refreshEntry) updateEntry();
    updateTool();
    if (ssid) {
      if (fw.version.known())
        snprintf(buf, sizeof(buf), UI(c6Summary),
                 (unsigned long)fw.version.major, (unsigned long)fw.version.minor,
                 (unsigned long)fw.version.patch, c6::target);
      else snprintf(buf, sizeof(buf), UI(c6Unknown), c6::target);
      text(c6Summary, buf);
      enable(releaseKey, !s.pcControl());
      enable(pcKey, s.bridge == Bridge::Ready || (!s.busy && s.online && !fw.updating()));
      text(caption(pcKey), s.pcControl() ? UI(pcOn) : UI(pcOff));
      if (s.pcControl() != lv_obj_has_state(pcKey, LV_STATE_CHECKED)) {
        lv_obj_set_state(pcKey, LV_STATE_CHECKED, s.pcControl());
        fill(pcKey, s.pcControl() ? mint : button);
        color(caption(pcKey), s.pcControl() ? bg : white);
      }
      text(pcHint, s.pcControl() ? UI(pcActive) :
                   !s.online ? UI(connectFirst) :
                   s.busy ? UI(waitCommand) :
                   UI(pcWarning));
      text(ssid, translate(net.message));
      snprintf(buf, sizeof(buf), "AP    %s%s\nClient    %s%s", net.apIp[0] ? "http://" : "",
               net.apIp[0] ? net.apIp : "--", net.staIp[0] ? "http://" : "", net.staIp[0] ? net.staIp : "--");
      text(password, buf);
      snprintf(buf, sizeof(buf), "%s   /   %04X:%04X   IF %u   /   Code %d", translate(s.usbLabel()), s.usb.vid,
               s.usb.pid, s.usb.interface, s.usb.error);
      text(usbDetail, buf);
      snprintf(buf, sizeof(buf), UI(packets),
               (unsigned long)s.received, (unsigned long)s.frames, (unsigned long)s.errors);
      text(usbCounts, buf);
      snprintf(buf, sizeof(buf), "%s\n%.20s   HW %.12s   FW %.12s", translate(s.connection()), s.model, s.hardware,
               s.firmware);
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
  color(caption(usbBadge), s.pcControl() ? purple
                           : s.paused         ? muted
                           : s.usb.failed() ? red
                           : s.online       ? mint
                           : s.usb.address  ? gold
                                            : muted);
  const bool visible = s.showValues();
  if (s.pcControl() && s.online)
    snprintf(buf, sizeof(buf), UI(protection), "USB-C / PC", !s.output ? "--" : s.mode ? "CV" : "CC", translate(s.fault()));
  else if (s.pcControl()) snprintf(buf, sizeof(buf), "USB-C   /   %s", translate(s.connection()));
  else if (s.online)
    snprintf(buf, sizeof(buf), UI(protection), s.model, !s.output ? "--" : s.mode ? "CV" : "CC", translate(s.fault()));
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
  enable(programKey, s.running || (s.online && !s.busy));
  text(caption(programKey), s.running ? UI(stop) : "Prog.");
  color(caption(programKey), s.running ? red : mint);
  text(notice, s.paused                              ? UI(reconnect)
               : s.message[0]                        ? translate(s.message)
               : !s.online                           ? UI(outputUnknown)
               : s.protection                        ? UI(protectedOutput)
               : !s.output && !s.allows({Output, 1}) ? UI(checkLimits)
               : s.output ? (s.mode ? UI(cv) : UI(cc))
                          : "");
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
