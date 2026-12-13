// The three rounded paths of installer/mark.svg (42 x 38). LVGL keeps the points by reference.
template <int scale>
void logo(Obj parent, int x, int y) {
  static constexpr lv_point_precise_t path[] = {{3 * scale, 19 * scale},  {11 * scale, 19 * scale},
                                                {18 * scale, 4 * scale},  {25 * scale, 34 * scale},
                                                {32 * scale, 19 * scale}, {39 * scale, 19 * scale}};
  for (int j = 0; j < 3; ++j) {
    auto stroke = lv_line_create(parent);
    lv_line_set_points(stroke, path + (j == 0 ? 0 : j + 1), j == 1 ? 2 : 3);
    lv_obj_set_pos(stroke, x, y);
    lv_obj_set_style_line_width(stroke, 4 * scale, 0);
    lv_obj_set_style_line_color(stroke, lv_color_hex(colors[j]), 0);
    lv_obj_set_style_line_rounded(stroke, true, 0);
  }
}
Obj splash = nullptr, startupBar;
uint32_t splashStart, finishStart;
constexpr int trackWidth = 384;
bool booting(const State& s, const c6::Status& fw) {
  const auto elapsed = lv_tick_elaps(splashStart);
  // Let USB and the C6 check run concurrently. Never wait for a supply or Wi-Fi association.
  if (!finishStart && elapsed >= 900 &&
      ((s.usb.stage != UsbStage::Starting && fw.stage != c6::Stage::Checking) || elapsed >= 1500))
    finishStart = elapsed;
  if (fw.updating() || (finishStart && elapsed - finishStart >= 400)) {
    for (auto* in = lv_indev_get_next(nullptr); in; in = lv_indev_get_next(in))
      if (lv_indev_get_state(in) == LV_INDEV_STATE_PRESSED) lv_indev_wait_release(in);
    lv_obj_delete(splash);
    splash = nullptr;
    return false;
  }
  int progress = 12 + std::min<uint32_t>(elapsed, 900u) * 288 / 900;
  if (finishStart) progress += std::min<uint32_t>(elapsed - finishStart, 260u) * (trackWidth - 300) / 260;
  lv_obj_set_width(startupBar, progress);
  return true;
}
