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
    snprintf(buf, sizeof(buf), UI(versions), (unsigned long)fw.version.major, (unsigned long)fw.version.minor,
             (unsigned long)fw.version.patch, c6::target);
  else
    snprintf(buf, sizeof(buf), UI(unknownVersion), c6::target);
  text(c6Versions, buf);
  switch (fw.stage) {
    case Stage::Checking:
      text(c6Headline, UI(checking));
      break;
    case Stage::Ready:
      text(c6Headline, UI(matches));
      break;
    case Stage::Different:
      text(c6Headline, UI(mismatch));
      break;
    case Stage::Unavailable:
      text(c6Headline, UI(unavailable));
      break;
    case Stage::StorageError:
      text(c6Headline, UI(storageError));
      break;
    case Stage::Error:
      text(c6Headline, *fw.error ? translate(fw.error) : UI(unconfirmed));
      break;
    case Stage::Success:
      text(c6Headline, UI(installed));
      break;
    case Stage::Restart:
      text(c6Headline, UI(restarting));
      break;
    case Stage::Installing:
      snprintf(buf, sizeof(buf), UI(installing), fw.percent);
      text(c6Headline, buf);
      break;
  }
  const bool blocked = current.busy || (current.attached && current.output);
  lv_obj_set_hidden(c6Close, fw.updating());
  lv_obj_set_hidden(c6Install, fw.updating());
  enable(c6Install, !blocked && !networkBusy && !fw.updating() && fw.stage != Stage::Checking);
  lv_obj_set_width(c6Progress,
                   fw.version.matches() && !fw.updating() ? 530 : std::max(1, int(fw.percent * 530 / 100)));
  text(c6Hint, fw.updating() ? UI(keepPower)
               : blocked     ? UI(stopFirst)
               : networkBusy ? UI(waitWifi)
                             : UI(flashWarning));
}
