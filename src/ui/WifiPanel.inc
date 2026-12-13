// Included in Ui.cpp to share its LVGL modal and styling helpers.
namespace radioUi {
WifiPlan plan;
Obj modes[3], apSecurity, scanKey, forgetKey, saveKey, selectedSsid, hint;
Obj liveStatus, apLine, staLine, apPass, webCode;
Obj qrCanvas, qrStatus;
uint32_t revision = 0;
bool active = false;
void close() {
  if (qrCanvas) wifiqr::stop();
  qrCanvas = nullptr;
  active = false;
  plan = {};
}
void update(const NetworkInfo& n) {
  if (!active || qrCanvas) return;
  char b[128];
  const bool ap = hasAp(plan.mode), client = hasClient(plan.mode);
  for (int j = 0; j < 3; ++j) {
    const bool selected = int(plan.mode) == j;
    fill(modes[j], selected ? mint : button);
    color(caption(modes[j]), selected ? bg : white);
    enable(modes[j], !n.busy);
  }
  text(caption(apSecurity), !ap ? UI(apOff) : plan.open ? UI(open) : UI(password));
  color(caption(apSecurity), ap && plan.open ? gold : white);
  enable(apSecurity, ap && !n.busy);
  enable(scanKey, !n.busy);
  enable(forgetKey, !n.busy && (n.client[0] || plan.scanned.ssid[0]));
  const char* clientName = plan.forget            ? UI(forgetting)
                           : plan.scanned.ssid[0] ? plan.scanned.ssid
                           : n.client[0]          ? n.client
                                                  : UI(noNetwork);
  text(selectedSsid, clientName);
  enable(saveKey, !n.busy && plan.valid(n.client[0]));
  text(hint, n.busy                               ? UI(wait)
             : client && !plan.valid(n.client[0]) ? UI(scanFirst)
             : plan.forget                        ? UI(forgetHint)
             : ap && plan.open                    ? UI(openHint)
             : client                             ? UI(codeHint)
                                                  : UI(apHint));
  text(liveStatus, translate(n.message));
  snprintf(b, sizeof(b), "AP    %s    %s%s", n.apIp[0] ? n.name : UI(disabled), n.apIp[0] ? "http://" : "",
           n.apIp);
  text(apLine, b);
  snprintf(b, sizeof(b), UI(apPassword), !n.apIp[0] ? "--" : n.open ? UI(unsecured) : n.password);
  text(apPass, b);
  snprintf(b, sizeof(b), "Client    %s%s", n.staIp[0] ? "http://" : "",
           n.staIp[0]          ? n.staIp
           : hasClient(n.mode) ? UI(disconnected)
                               : UI(disabled));
  text(staLine, b);
  snprintf(b, sizeof(b), UI(webCode), n.requireCode() ? n.code : UI(apOnly));
  text(webCode, b);
}
void show(bool reset) {
  auto n = network.snapshot();
  if (reset) {
    plan = {};
    plan.mode = n.mode;
    plan.open = n.open;
  }
  active = true;
  auto p = modal(122, 1036, UI(wifi));
  label(p, 28, 95, UI(mode), muted);
  const char* names[] = {"Access Point", "Client", "AP + Client"};
  for (int j = 0; j < 3; ++j)
    modes[j] = key(p, 26 + j * 182, 128, 170, 72, names[j], 121 + j, button, white, &dps_font_16);
  label(p, 28, 248, UI(apAccess), white);
  apSecurity = key(p, 330, 224, 230, 68, "", 124, button, white, &dps_font_16);
  label(p, 28, 328, UI(clientNetwork), muted);
  selectedSsid = label(p, 28, 367, "", white, &lv_font_montserrat_20);
  lv_obj_set_width(selectedSsid, 528);
  lv_label_set_long_mode(selectedSsid, LV_LABEL_LONG_DOT);
  scanKey = key(p, 26, 420, 334, 72, UI(scan), 125, button, mint);
  forgetKey = key(p, 372, 420, 188, 72, UI(forget), 126, button, white, &dps_font_16);
  hint = label(p, 28, 522, "", gold);
  lv_obj_set_width(hint, 530);
  saveKey = key(p, 26, 589, 534, 76, UI(apply), 127, mint, bg, &lv_font_montserrat_24);
  box(p, 28, 699, 530, 1, line, 0);
  liveStatus = label(p, 28, 726, "", mint);
  apLine = label(p, 28, 782, "", white);
  apPass = label(p, 28, 834, "", muted);
  staLine = label(p, 28, 886, "", white);
  webCode = label(p, 28, 938, "", mint, &lv_font_montserrat_20);
  update(n);
}
void back() {
  auto keep = plan;
  closeModal();
  plan = keep;
  show(false);
}
void scan() {
  auto keep = plan;
  closeModal();
  plan = keep;
  active = true;
  auto p = modal(135, 995, UI(qrTitle));
  lv_obj_set_x(p, 36);
  lv_obj_set_width(p, 648);
  lv_obj_set_x(lv_obj_get_child(p, 1), 556);
  label(p, 24, 106, UI(scanHint), muted);
  qrStatus = label(p, 24, 800, UI(cameraStart), mint);
  lv_obj_set_width(qrStatus, 598);
  key(p, 24, 878, 600, 76, UI(back), 128, button, white, &dps_font_16);
  revision = 0;
  auto buf =
      lv_draw_buf_create(wifiqr::previewWidth, wifiqr::previewHeight, LV_COLOR_FORMAT_RGB565, LV_STRIDE_AUTO);
  if (!buf) {
    active = false;
    text(qrStatus, UI(noMemory));
    return;
  }
  lv_draw_buf_clear(buf, nullptr);
  qrCanvas = lv_canvas_create(p);
  lv_canvas_set_draw_buf(qrCanvas, buf);
  lv_obj_set_pos(qrCanvas, 24, 162);
  lv_obj_add_event_cb(
      qrCanvas,
      [](lv_event_t* e) { lv_draw_buf_destroy(static_cast<lv_draw_buf_t*>(lv_event_get_user_data(e))); },
      LV_EVENT_DELETE, buf);
  if (!wifiqr::start()) text(qrStatus, UI(cameraBusy));
}
void tick(const NetworkInfo& n, uint32_t now) {
  if (!active) return;
  static uint32_t last = 0;
  if (now - last < 120) return;
  last = now;
  if (!qrCanvas) return update(n);
  auto buf = lv_canvas_get_draw_buf(qrCanvas);
  if (wifiqr::copyPreview(reinterpret_cast<uint16_t*>(buf->data), buf->data_size / 2, revision))
    lv_obj_invalidate(qrCanvas);
  if (wifiqr::takeResult(plan.scanned)) {
    plan.forget = false;
    if (plan.mode == WifiMode::Ap) plan.mode = WifiMode::Both;
    return back();
  }
  using Q = wifiqr::State;
  switch (wifiqr::state()) {
    case Q::Scanning:
      text(qrStatus, UI(scanning));
      break;
    case Q::NotWifi:
      text(qrStatus, UI(notWifi));
      break;
    case Q::Unsupported:
      text(qrStatus, UI(unsupported));
      break;
    case Q::Invalid:
      text(qrStatus, UI(invalidCode));
      break;
    case Q::TimedOut:
      text(qrStatus, UI(timeout));
      break;
    case Q::CameraError: {
      auto e = wifiqr::diagnostic();
      char b[120];
      snprintf(b, sizeof(b), UI(cameraError), e.stage, e.code);
      text(qrStatus, b);
      break;
    }
    default:
      break;
  }
}
void action(int id) {
  if (id == 120) {
    if (overlay) closeModal();
    return show(true);
  }
  if (id == 125) return scan();
  if (id == 128) return back();
  if (id <= 123) plan.mode = WifiMode(id - 121);
  if (id == 124) plan.open = !plan.open;
  if (id == 126) {
    plan = {};
    plan.forget = true;
  }
  if (id == 127 && network.apply(plan)) {
    plan.scanned = {};
    plan.forget = false;
  }
  update(network.snapshot());
}
}  // namespace radioUi
