"use strict";
const editor = $("#scripts"),
  library = $("#library"),
  source = $("#source"),
  scriptName = $("#scriptName");
const feedback = $("#feedback");
let entries = [],
  slot = 0,
  writable = false,
  plan,
  checking,
  requestId = 0,
  saving = false,
  scriptSession;
const example = `repeat 3
out G54 current >= 0.500 0.025
wait G53 rising 30 20 down
ramp 0.00 3.30 4
hold 3.30 2
ramp 3.30 1.00 2
triangle 1.00 3.30 0.25
ramp 1.00 0.00 2`;
$("#reference").textContent =
  t(
    `Eine Anweisung pro Zeile, Dezimalpunkt, # für Kommentare. 32 Abschnitte. Beispiel mit GPIO über „Neu“.
once | repeat [Anzahl] · gesamter Verlauf
hold V Sekunden · ramp StartV ZielV Sekunden
sine, triangle, square, rise, fall, steps jeweils mit Minimum Maximum Hz (0.01–0.50)
wait G53 rising 30 20 down · Flanke, Timeout in s (0 ohne), Entprellung in ms, up/down/float
Ereignisse rising, falling, change, high, low
out G54 current >= 0.500 0.025 · Messwert und Hysterese in V, A oder W. voltage, current, power mit < <= > >=. Vor den Abschnitten angeben.
Nur freie 3,3-V-Pins verwenden. Stopp hält den letzten Sollwert. AUS schaltet den Ausgang aus.`,
    `One instruction per line. Use a decimal point and # for comments. Up to 32 segments. New loads a GPIO example.
once | repeat [count] · entire profile
hold V seconds · ramp startV endV seconds
sine, triangle, square, rise, fall, steps followed by minV maxV Hz (0.01–0.50)
wait G53 rising 30 20 down · edge, timeout in s (0 disables), debounce in ms, up/down/float
Events rising, falling, change, high, low
out G54 current >= 0.500 0.025 · measurement and hysteresis in V, A or W. Use voltage, current, power and < <= > >= before the first segment.
Use free 3.3 V pins only. Stop holds the last setpoint. OFF switches output off.`,
  ) + "\nPORT.A G53 G54 · EXT G0 G1 G49 G50 · M5-Bus G2 G3 G4 G16 G45 G47 G48 G51";

async function scriptApi(body) {
  const headers = { "X-DPS-Control": "1" };
  if (en) headers["X-DPS-Language"] = "en";
  if (state.codeRequired) headers["X-DPS-Code"] = $("#webCode").value;
  const response = await fetch("/api/scripts", {
    method: "POST",
    headers,
    body,
    signal: AbortSignal.timeout(3500),
  });
  if (response.status === 403) throw Error(t("Web-Code am Tab5 prüfen.", "Check the Tab5 web code."));
  if (!response.ok) throw Error(await response.text());
  return response.json();
}
function renderScripts() {
  $("#openScripts").disabled = state.session == null || state.lost || !!state.pc || !!state.running;
  if (!editor.open) return;
  const locked = !entries.length || saving;
  for (const el of [scriptName, source, library, $("#newScript"), $("#duplicate")]) el.disabled = locked;
  $("#saveScript").disabled =
    locked || !writable || !plan || !scriptName.value.trim() || state.busy || state.lost;
  $("#resetScript").disabled = locked || !writable || !entries[slot]?.modified || state.busy || state.lost;
  $("#scriptOff").hidden = !state.output || !state.canDisable;
  const ready =
    state.online &&
    !state.pc &&
    !state.busy &&
    state.output &&
    state.fault === "OK" &&
    state.ma > 0 &&
    (!state.ocp || state.ma <= state.ocp) &&
    plan &&
    plan.high <= state.maxV &&
    (!state.ovp || plan.high <= state.ovp) &&
    state.session === scriptSession;
  $("#runScript").disabled = locked || (!ready && !state.running);
  $("#runScript").textContent = state.running ? t("Stopp", "Stop") : t("Starten", "Run");
  if (plan) {
    $("#summary").textContent =
      (ready
        ? t("Start ", "Starts at ") + fmt(0, plan.points[0]) + " V"
        : !state.online
          ? t("DPS getrennt", "DPS offline")
          : !state.output
            ? t("Ausgang manuell einschalten", "Enable output manually")
            : t("Verbindung und Schutz prüfen", "Check connection and protection")) +
      " · " +
      t("Trigger ", "Triggers ") +
      plan.waits +
      " · " +
      t("GPIO-Ausgänge ", "GPIO outputs ") +
      plan.outputs;
  }
}
function checkScript() {
  clearTimeout(checking);
  const id = ++requestId;
  const code = source.value;
  plan = null;
  feedback.textContent = "";
  $("#bytes").textContent = new TextEncoder().encode(code).length + " / 1536 B";
  $("#preview polyline").removeAttribute("points");
  for (const sel of ["#bounds", "#duration", "#summary"]) $(sel).textContent = "";
  renderScripts();
  checking = setTimeout(async () => {
    try {
      const result = await scriptApi("check\n" + code);
      if (requestId !== id) return;
      plan = result;
      $("#bounds").textContent = fmt(0, plan.low) + " – " + fmt(0, plan.high) + " V";
      $("#duration").textContent =
        (plan.cycles || "∞") +
        " × " +
        (plan.ms / 1000).toFixed(2) +
        " s" +
        (plan.waits ? t(" + Wartezeit", " + waits") : "");
      $("#preview polyline").setAttribute(
        "points",
        plan.points
          .map((mv, j) => {
            const y = plan.high === plan.low ? 50 : 90 - (80 * (mv - plan.low)) / (plan.high - plan.low);
            return (520 * j) / (plan.points.length - 1) + "," + y;
          })
          .join(" "),
      );
    } catch (e) {
      if (requestId === id) feedback.textContent = e.message;
    }
    renderScripts();
  }, 220);
}
function displayName(entry) {
  return entry.modified ? entry.name : t(entry.name, entry.english || entry.name);
}
function selectScript(index, draft) {
  slot = index;
  library.value = String(slot);
  const item = draft || entries[slot];
  scriptName.value = displayName(item);
  source.value = item.source;
  $("#resetScript").textContent = slot < 6 ? t("Zurücksetzen", "Reset") : t("Löschen", "Delete");
  checkScript();
}
function setLibrary(data) {
  entries = data.items;
  writable = data.writable;
  const warning = $("#storageWarning");
  warning.hidden = !!writable;
  if (!writable) {
    const reasons = {
      nonempty: t(
        "Vorhandene Daten sind nicht lesbar und bleiben erhalten.",
        "Existing data could not be opened and has been preserved.",
      ),
      missing: t("Skriptpartition fehlt.", "Script partition missing."),
      read: t("Flash-Lesefehler.", "Flash read failed."),
      initialize: t(
        "Einrichtung des leeren Speichers fehlgeschlagen.",
        "Empty storage could not be initialized.",
      ),
      mount: t("LittleFS konnte nicht eingebunden werden.", "LittleFS could not be mounted."),
    };
    warning.querySelector("span").textContent =
      t("Skriptspeicher nicht verfügbar. ", "Script storage unavailable. ") + (reasons[data.storage] || "");
    const link = warning.querySelector("a");
    link.hidden = data.storage !== "nonempty";
    link.textContent = t("Speicher über USB prüfen", "Check storage over USB");
  }
  library.replaceChildren();
  entries.forEach((entry, index) => {
    const number = index < 6 ? "T" + (index + 1) : "S" + (index - 5);
    library.add(new Option(number + " · " + (displayName(entry) || t("Frei", "Empty")), String(index)));
  });
}
function newDraft(name, code) {
  const empty = entries.findIndex((item) => !item.source);
  if (empty < 0) {
    feedback.textContent = t("Kein freier Platz.", "No free slots.");
    return;
  }
  selectScript(empty, { name, source: code });
  scriptName.select();
}
async function openScripts(quick) {
  scriptSession = state.session;
  if (state.codeRequired && !/^\d{8}$/.test($("#webCode").value)) {
    program.close();
    $("#webCode").focus();
    return;
  }
  try {
    const data = await scriptApi("list");
    setLibrary(data);
    program.close();
    editor.showModal();
    if (quick) {
      const op = ["sine", "triangle", "square", "rise", "fall", "steps"][shape.selectedIndex];
      const code =
        (playback.value === "1" ? "repeat" : "once") +
        "\n" +
        [op, a.value, b.value, frequency.value].join(" ");
      selectScript(shape.selectedIndex, { name: shape.selectedOptions[0].textContent, source: code });
    } else selectScript(slot);
  } catch (error) {
    program.close();
    lastError = error.message;
    errorUntil = Date.now() + 4000;
  }
}
async function scriptAction(action) {
  if (saving) return;
  if (
    action === "reset" &&
    !confirm(t("Gespeicherte Änderung löschen?", "Remove the saved script or restore the template?"))
  )
    return;
  saving = true;
  renderScripts();
  try {
    const body =
      action === "run"
        ? "run," + scriptSession + "\n" + source.value
        : [action, slot, entries[slot].revision].join(",") +
          (action === "save" ? "\n" + scriptName.value.trim() + "\n" + source.value : "");
    const data = await scriptApi(body);
    if (action === "run") editor.close();
    else {
      setLibrary(data);
      selectScript(slot);
      feedback.textContent = t("Auf Tab5 gespeichert.", "Saved on Tab5.");
    }
  } catch (e) {
    feedback.textContent = e.message;
  } finally {
    saving = false;
    renderScripts();
  }
}
$("#openScripts").onclick = () => openScripts(false);
$("#toScript").onclick = () => openScripts(true);
$("#newScript").onclick = () => newDraft(t("GPIO-Rampe", "GPIO ramp"), example);
$("#duplicate").onclick = () => newDraft(scriptName.value.slice(0, 17) + t(" Kopie", " copy"), source.value);
$("#closeScripts").onclick = () => editor.close();
editor.onclose = () => {
  clearTimeout(checking);
  requestId++;
};
library.onchange = () => selectScript(Number(library.value));
source.oninput = checkScript;
scriptName.oninput = renderScripts;
$("#saveScript").onclick = () => scriptAction("save");
$("#resetScript").onclick = () => scriptAction("reset");
$("#runScript").onclick = () => {
  if (state.running) {
    editor.close();
    send(state.session, 4, 0);
  } else scriptAction("run");
};
$("#scriptOff").onclick = () => {
  editor.close();
  send(state.session, 219, 0);
};
