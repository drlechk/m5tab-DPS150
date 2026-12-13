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
    text(info, !s.online  ? UI(offline)
               : s.output ? UI(disableFirst)
               : !fits    ? UI(outside)
               : !same    ? UI(overwrite)
               : !safe    ? UI(checkProtection)
                          : UI(recallHint));
  } else {
    if (!selectedScript.size()) return;
    if (!selectedScript.adjustable()) {
      bool valid = selectedScript.canRun(s);
      enable(primary, !s.busy && valid);
      text(info, !s.online ? UI(offline) : !s.output ? UI(enableFirst) : !valid ? UI(checkRange) : "");
      return;
    }
    enable(primary, !s.busy && s.canRun(wave));
    text(info, !s.online                   ? UI(offline)
               : wave.low >= wave.high     ? UI(rangeError)
               : !s.output                 ? UI(enableFirst)
               : !s.canRun(wave)           ? UI(checkRange)
               : wave.shape == Shape::Fall ? UI(startsHigh)
                                           : UI(startsLow));
  }
}
void updateFrequency() {
  char b[80];
  if (wave.sweep())
    snprintf(b, sizeof(b), UI(duration), 1000. / wave.mhz,
             (wave.high - wave.low) * wave.mhz / 1e6 * (wave.shape == Shape::Fall ? -1 : 1));
  else
    snprintf(b, sizeof(b), UI(period), wave.mhz / 1000., 1000. / wave.mhz);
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
      auto k = key(p, 26 + j % 2 * 274, 104 + j / 2 * 96, 260, 84, b, 100 + j, j == slotIndex ? mint : button,
                   j == slotIndex ? bg : white);
      lv_obj_set_style_text_align(caption(k), LV_TEXT_ALIGN_CENTER, 0);
    }
    snprintf(b, sizeof(b), UI(editSlot), slotIndex + 1);
    label(p, 28, 419, b, white, &lv_font_montserrat_20);
    key(p, 280, 399, 280, 60, UI(useCurrent), 106, button, white);
  } else {
    for (int j = 0; j < 2; ++j) {
      bool active = j == int(scriptPage);
      key(p, 26 + j * 274, 90, 260, 56, j ? UI(customScripts) : UI(templates), 148 + j, active ? line : panel,
          active ? mint : muted);
    }
    for (int j = 0; j < 6; ++j) {
      int id = j + (scriptPage ? 6 : 0);
      auto item = scripts.get(id, german);
      bool selected = scriptIndex == id;
      auto k =
          key(p, 26 + j % 2 * 274, 162 + j / 2 * 64, 260, 54, item.name.empty() ? "--" : item.name.c_str(),
              150 + id, selected ? mint : button, selected ? bg : white, &dps_font_16);
      enable(k, !item.name.empty());
      lv_obj_set_width(caption(k), 242);
      lv_label_set_long_mode(caption(k), LV_LABEL_LONG_MODE_DOTS);
      lv_obj_set_style_text_align(caption(k), LV_TEXT_ALIGN_CENTER, 0);
    }
    if (!selectedScript.size()) {
      label(p, 28, 406, UI(webScripts), muted);
      return;
    }
    static lv_point_precise_t curve[121];
    bool quick = selectedScript.adjustable();
    int low = selectedScript.minimum(), high = selectedScript.maximum();
    for (int j = 0; j <= 120; ++j) {
      auto mv = selectedScript.preview(j, 120);
      float part = quick ? wave.fraction(j / 120.f) : high == low ? .5f : float(mv - low) / (high - low);
      curve[j] = {lv_value_precise_t(j * 4), lv_value_precise_t(72 - 68 * part)};
    }
    auto trace = lv_line_create(p);
    lv_line_set_points(trace, curve, 121);
    lv_obj_set_pos(trace, 54, 374);
    lv_obj_set_style_line_color(trace, lv_color_hex(gold), 0);
    lv_obj_set_style_line_width(trace, 4, 0);
    if (!quick) {
      label(p, 28, 485, scriptName.c_str(), white, &lv_font_montserrat_20);
      snprintf(b, sizeof(b), "%.2f V   -   %.2f V", low / 1000., high / 1000.);
      label(p, 28, 534, b, gold, &lv_font_montserrat_32);
      snprintf(b, sizeof(b), UI(scriptSummary), selectedScript.voltage(0) / 1000., selectedScript.size());
      label(p, 28, 606, b, white);
      if (selectedScript.repeats())
        snprintf(b, sizeof(b), UI(scriptCycles), selectedScript.duration() / 1000., selectedScript.repeats());
      else
        snprintf(b, sizeof(b), "%.2f s   /   %s", selectedScript.duration() / 1000., UI(periodic));
      label(p, 28, 652, b, muted);
      std::string inputs, outputs;
      uint64_t seen = 0;
      for (unsigned j = 0; j < selectedScript.size(); ++j) {
        auto& gate = selectedScript.gate(j);
        if (gate.pin < 0 || (seen & (1ULL << gate.pin))) continue;
        seen |= 1ULL << gate.pin;
        inputs += "  G" + std::to_string(gate.pin);
      }
      for (unsigned j = 0; j < selectedScript.outputs(); ++j)
        outputs += "  G" + std::to_string(selectedScript.output(j).pin);
      if (!inputs.empty()) {
        auto pins = label(p, 28, 697, ("IN  " + inputs).c_str(), purple);
        lv_obj_set_width(pins, 530);
        lv_label_set_long_mode(pins, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
      }
      if (!outputs.empty()) label(p, 28, 737, ("OUT  " + outputs).c_str(), mint);
      info = label(p, 28, 790, "", gold);
      primary = key(p, 26, 852, 534, 84, UI(start), 113, mint, bg, &lv_font_montserrat_24);
      label(p, 28, 966, UI(scriptStop), muted);
      updateTool();
      return;
    }
    freqLabel = label(p, 28, 466, "", white, &lv_font_montserrat_20);
    key(p, 26, 510, 72, 66, "-", 111);
    key(p, 488, 510, 72, 66, "+", 112);
    frequency = lv_slider_create(p);
    lv_obj_set_pos(frequency, 133, 536);
    lv_obj_set_size(frequency, 320, 14);
    lv_slider_set_range(frequency, 1, 50);
    lv_slider_set_orientation(frequency, LV_SLIDER_ORIENTATION_HORIZONTAL);
    lv_obj_set_ext_click_area(frequency, 24);
    lv_obj_set_style_bg_color(frequency, lv_color_hex(mint), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(frequency, lv_color_hex(mint), LV_PART_KNOB);
    lv_obj_set_style_pad_all(frequency, 14, LV_PART_KNOB);
    lv_obj_add_event_cb(
        frequency,
        [](lv_event_t*) {
          auto tick = lv_slider_get_value(frequency);
          wave.mhz = 10 * (wave.sweep() ? 51 - tick : tick);
          updateFrequency();
        },
        LV_EVENT_VALUE_CHANGED, nullptr);
    updateFrequency();
  }
  for (int j = 0; j < 2; ++j) {
    bool amps = memory && j;
    int value = memory ? (j ? draft.ma : draft.mv) : (j ? wave.high : wave.low);
    int x = 26 + j * 274;
    label(p, x, memory ? 496 : 598, memory ? fieldName(j) : (j ? "Maximum" : "Minimum"), muted);
    snprintf(b, sizeof(b), "%.*f %s", amps ? 3 : 2, value / 1000., amps ? "A" : "V");
    key(p, x, memory ? 532 : 628, 260, memory ? 90 : 68, b, 107 + j, button, colors[amps ? 1 : 0],
        &lv_font_montserrat_28);
  }
  info = label(p, 28, memory ? 666 : 716, "", gold);
  lv_obj_set_width(info, 530);
  if (memory) {
    snprintf(b, sizeof(b), UI(saveSlot), slotIndex + 1);
    primary = key(p, 26, 764, 260, 84, b, 109, button, white);
    recall = key(p, 300, 764, 260, 84, UI(recall), 110, mint, bg, &dps_font_16);
    label(p, 28, 890, UI(discard), muted);
  } else {
    const bool once = wave.single();
    key(p, 26, 760, 260, 64, UI(oneCycle), 146, once ? mint : button, once ? bg : white);
    key(p, 300, 760, 260, 64, UI(periodic), 147, once ? button : mint, once ? white : bg);
    primary = key(p, 26, 852, 534, 84, UI(start), 113, mint, bg, &lv_font_montserrat_24);
    label(p, 28, 966, once ? UI(once) : UI(repeat), muted);
  }
  updateTool();
}
void selectScript(int index) {
  scriptPage = index >= 6;
  auto item = scripts.get(index, german);
  if (item.source.empty()) {
    index = -1;
    for (unsigned j = 6; j < ScriptLibrary::slots; ++j) {
      item = scripts.get(j, german);
      if (!item.source.empty()) {
        index = j;
        break;
      }
    }
  }
  auto revision = item.revision();
  if (index != scriptIndex || revision != selectedRevision) {
    scriptIndex = index;
    scriptName = item.name;
    selectedRevision = revision;
    selectedScript.compile(item.source);
    if (selectedScript.adjustable()) wave = selectedScript.first();
  }
  showTool(Tool::Program);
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
    if (current.running)
      device.stopProgram(current.session);
    else
      selectScript(scriptIndex < 0 ? 6 : scriptIndex);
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
    if (id == 113 && scripts.get(scriptIndex, german).revision() != selectedRevision) {
      closeModal();
      selectScript(scriptIndex);
      return;
    }
    bool ok = id == 113 ? (selectedScript.adjustable() ? device.startProgram(current.session, wave)
                                                       : device.startScript(current.session, selectedScript))
                        : device.memory(current.session, slotIndex, draft, id == 109);
    if (ok)
      closeModal();
    else
      text(info, UI(changed));
  }
}
