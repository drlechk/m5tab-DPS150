const program = $("#program"),
  a = $("#a"),
  b = $("#b"),
  frequency = $("#freq");
const shape = $("#shape"),
  playback = $("#playback");
let explicitPlayback = false;
playback.onchange = () => {
  explicitPlayback = true;
  checkProgram();
};
const traces = [
  "M4 82 C82 82 82 10 160 10 S238 82 316 82",
  "M4 82 L160 10 L316 82",
  "M4 82 H160 V10 H316",
  "M4 82 L316 10",
  "M4 10 L316 82",
  "M4 82" + " h31.2 v-7.2".repeat(10),
];
shape.onchange = () => {
  if (!explicitPlayback) playback.value = shape.selectedIndex < 3 ? "1" : "0";
  $("#osc path").setAttribute("d", traces[shape.selectedIndex]);
  checkProgram();
};
let memoryMode,
  selected = 0,
  programSession,
  lastWave = [0, 1000];
function selectSlot(j) {
  selected = j;
  const [mv, ma] = state.presets[j];
  a.value = fmt(0, mv < 0 ? state.mv : mv);
  b.value = fmt(1, ma < 0 ? state.ma : ma);
  checkProgram();
}
const slots = Array.from({ length: 6 }, (_, j) => {
  const btn = document.createElement("button");
  btn.onclick = () => selectSlot(j);
  $("#slots").append(btn);
  return btn;
});
function openProgram(memory) {
  memoryMode = memory;
  programSession = state.session;
  $("#programTitle").textContent = memory
    ? t("DPS-Speicher", "DPS memory")
    : t("Spannungsprogramm", "Voltage program");
  $("#osc").hidden = $("#toScript").hidden = memory;
  $("#bank").hidden = $("#saveSlot").hidden = !memory;
  $("#labelA").textContent = memory ? t("Spannung in V", "Voltage in V") : "Minimum in V";
  $("#labelB").textContent = memory ? t("Stromlimit in A", "Current limit in A") : "Maximum in V";
  b.step = memory ? "0.001" : "0.01";
  if (memory) selectSlot(selected);
  else {
    a.value = fmt(0, lastWave[0]);
    b.value = fmt(0, lastWave[1]);
    checkProgram();
  }
  program.showModal();
}
function checkProgram() {
  const s = state,
    memory = memoryMode;
  const m = Math.round(a.valueAsNumber * 1000),
    n = Math.round(b.valueAsNumber * 1000);
  a.max = fmt(0, s.maxV);
  b.max = memory ? fmt(1, s.maxI) : a.max;
  const valid = a.value && b.value && a.validity.valid && b.validity.valid;
  const ready = valid && s.online && !s.busy && !inFlight && programSession === s.session;
  $("#programOff").hidden = !s.output || !s.canDisable;
  $("#programLimits").textContent = "Max. " + a.max + " V · " + fmt(1, s.maxI) + " A";
  let hint;
  if (memory) {
    slots.forEach((btn, j) => {
      const [v, i] = s.presets[j];
      const title = "M" + (j + 1) + "\n" + (v < 0 ? "–" : fmt(0, v) + " V\n" + fmt(1, i) + " A");
      if (btn.textContent !== title) btn.textContent = title;
      btn.setAttribute("aria-pressed", j === selected);
    });
    const same = s.presets[selected][0] === m && s.presets[selected][1] === n;
    const safe = (!s.ovp || m <= s.ovp) && (!s.ocp || n <= s.ocp);
    $("#saveSlot").textContent = "M" + (selected + 1) + t(" speichern", " · Save");
    $("#saveSlot").disabled = !ready || !!s.output || same;
    $("#run").textContent = t("Übernehmen", "Apply");
    $("#run").disabled = !ready || !!s.output || !same || !safe;
    hint = s.output
      ? t("Zuerst den Ausgang ausschalten.", "Switch the output off first.")
      : !valid
        ? t("Werte und Schrittweiten prüfen.", "Check values and steps.")
        : !same
          ? t("Speichern überschreibt diesen Platz im DPS.", "Save replaces this slot on the DPS.")
          : !safe
            ? t("Schutzschwellen prüfen.", "Check protection limits.")
            : t(
                "Übernehmen setzt beide Sollwerte. Der Ausgang bleibt aus.",
                "Apply sets both limits and leaves output off.",
              );
  } else {
    const safe = s.fault === "OK" && (!s.ovp || n <= s.ovp) && (!s.ocp || s.ma <= s.ocp) && s.ma > 0;
    const range = valid && m < n && frequency.value && frequency.validity.valid;
    const single = playback.value === "0";
    $("#timing").textContent =
      single && frequency.validity.valid && frequency.valueAsNumber > 0
        ? t("Tempo in Hz · einmalig in ", "Rate in Hz · one cycle in ") +
          (1 / frequency.valueAsNumber).toFixed(2) +
          " s"
        : t("Frequenz in Hz", "Frequency in Hz");
    $("#run").textContent = t("Programm starten", "Start program");
    $("#run").disabled = !ready || !s.output || !safe || !range;
    hint = !range
      ? t(
          "Spannungsbereich und Frequenz (0,01 bis 0,50 Hz) prüfen.",
          "Check voltage range and frequency (0.01–0.50 Hz).",
        )
      : !s.output
        ? t("Ausgang vor dem Start manuell einschalten.", "Manually enable output before starting.")
        : !safe
          ? t("Stromlimit und Schutz prüfen.", "Check current and protection limits.")
          : (shape.selectedIndex === 4
              ? t("Start am Maximum. ", "Starts at maximum. ")
              : t("Start am Minimum. ", "Starts at minimum. ")) +
            (single
              ? t("Endwert bleibt stehen. ", "Holds the final value. ")
              : t("Stopp hält den letzten Wert. ", "Stop holds the last value. ")) +
            t("AUS schaltet den Ausgang aus.", "OFF switches the output off.");
  }
  $("#programHint").textContent = hint;
}
$("#memory").onclick = () => openProgram(true);
$("#sine").onclick = () => (state.running ? send(state.session, 4, 0) : openProgram(false));
$("#closeProgram").onclick = () => program.close();
$("#programOff").onclick = () => {
  program.close();
  send(state.session, 219, 0);
};
$("#copySet").onclick = () => {
  a.value = fmt(0, state.mv);
  b.value = fmt(1, state.ma);
  checkProgram();
};
$("#freqSlider").oninput = (e) => {
  frequency.value = (e.target.value / 100).toFixed(2);
};
frequency.oninput = () => {
  $("#freqSlider").value = frequency.valueAsNumber * 100;
};
program.oninput = checkProgram;
function applyProgram(save) {
  checkProgram();
  if ($(save ? "#saveSlot" : "#run").disabled) return;
  const m = Math.round(a.valueAsNumber * 1000),
    n = Math.round(b.valueAsNumber * 1000);
  program.close();
  if (memoryMode) send(programSession, save ? 1 : 2, selected + 1, { mv: m, ma: n });
  else {
    lastWave = [m, n];
    send(programSession, 3, m, {
      mv: n,
      ma: Math.round(frequency.valueAsNumber * 1000),
      shape: shape.selectedIndex,
      repeat: Number(playback.value),
    });
  }
}
$("#saveSlot").onclick = () => applyProgram(true);
$("#run").onclick = () => applyProgram(false);
