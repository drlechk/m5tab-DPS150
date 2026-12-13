"use strict";
const $ = (s) => document.querySelector(s),
  dialog = $("dialog"),
  input = $('input[type="text"]'),
  slider = $("#slider");
const channels = [
  [t("Spannung", "Voltage"), "V", "v", 2],
  [t("Strom", "Current"), "A", "i", 3],
  [t("Leistung", "Power"), "W", "w", 2],
];
const fields = [
  [t("Sollspannung", "Set voltage"), "mv", 193],
  [t("Stromlimit", "Current limit"), "ma", 194],
  [t("Überspannung · OVP", "Overvoltage · OVP"), "ovp", 209],
  [t("Überstrom · OCP", "Overcurrent · OCP"), "ocp", 210],
];
const colors = channels.map((c) => getComputedStyle(document.documentElement).getPropertyValue("--" + c[2]));
let state = {},
  samples = [],
  frozen = null,
  seconds = 15,
  edit,
  lastError = "",
  errorUntil = 0,
  inFlight = false;
const metrics = channels.map(([name, unit], k) => {
  const o = document.createElement("div");
  o.className = "metric card";
  o.style.setProperty("--c", colors[k]);
  o.innerHTML =
    "<div>" + name + "<span>" + unit + '</span></div><strong>–</strong><div class="track"><i></i></div>';
  $(".metrics").append(o);
  return o;
});
const controls = fields.map(([name], k) => {
  const o = document.createElement("button");
  o.disabled = true;
  o.style.setProperty("--c", colors[k % 2]);
  o.innerHTML = "<span>" + name + "<small></small></span><b>–</b>";
  o.onclick = () => openEditor(k);
  $("#fields").append(o);
  return o;
});
const max = (k, s) => [s.maxV, s.maxI, 30000, 5100][k];
const fmt = (k, n) => (n / 1000).toFixed(channels[k % 2][3]);
function syncSlider() {
  if (slider.hidden) return;
  const { k } = edit;
  slider.max = fmt(k, max(k, state));
  slider.disabled = !state.online || !max(k, state);
  const value = Number(input.value.trim().replace(",", "."));
  if (Number.isFinite(value)) slider.value = String(value);
}
input.oninput = () => {
  $("#error").textContent = "";
  syncSlider();
};
slider.oninput = () => {
  input.value = slider.valueAsNumber.toFixed(channels[edit.k][3]);
  $("#error").textContent = "";
};
function updateHint(k) {
  $("#hint").textContent =
    "Max. " +
    fmt(k, max(k, state)) +
    " " +
    channels[k % 2][1] +
    t(" · Schritt ", " · Step ") +
    (k % 2 ? t("0,001 A", "0.001 A") : t("0,01 V", "0.01 V")) +
    (state.output
      ? t(" · Bei aktivem Ausgang wirkt „Setzen“ sofort.", " · Set takes effect immediately with output on.")
      : "");
}
function openEditor(k) {
  if (!state.online || state.busy) return;
  edit = { ...state, k };
  input.hidden = k === 4;
  slider.hidden = k >= 2;
  $("#error").textContent = "";
  $("#apply").textContent = k === 4 ? t("Einschalten", "Switch on") : t("Setzen", "Set");
  if (k === 4) {
    $("#title").textContent = t("Ausgang einschalten?", "Switch output on?");
    $("#hint").textContent = fmt(0, state.mv) + " V  /  " + fmt(1, state.ma) + " A";
  } else {
    let unit = channels[k % 2][1];
    $("#title").textContent = fields[k][0] + " in " + unit;
    input.value = fmt(k, state[fields[k][1]]);
    if (!slider.hidden) {
      slider.step = k === 0 ? "0.01" : "0.001";
      slider.style.accentColor = colors[k];
      syncSlider();
    }
    updateHint(k);
  }
  dialog.showModal();
  if (!input.hidden) input.select();
}
$("#cancel").onclick = () => dialog.close();
$("#on").onclick = () => openEditor(4);
$("#modalOff").onclick = () => {
  dialog.close();
  send(state.session, 219, 0);
};
$("#off").onclick = () => send(state.session, 219, 0);
$("form").onsubmit = (e) => {
  e.preventDefault();
  const { k, session } = edit;
  if (
    !state.online ||
    session !== state.session ||
    state.busy ||
    (k === 4 && (state.mv !== edit.mv || state.ma !== edit.ma || !state.canEnable))
  ) {
    $("#error").textContent = t("Status geändert. Bitte neu öffnen.", "State changed. Reopen this dialog.");
    return;
  }
  if (k === 4) {
    dialog.close();
    send(session, 219, 1, edit);
    return;
  }
  const val = input.value.trim().replace(",", ".");
  const n = Math.round(Number(val) * 1000);
  if (
    !/^\d{1,2}(\.\d{1,3})?$/.test(val) ||
    n > max(k, state) ||
    (!(k % 2) && n % 10) ||
    (k >= 2 && n === 0)
  ) {
    $("#error").textContent = t("Bitte Bereich und Schrittweite prüfen.", "Check the range and step size.");
    return;
  }
  dialog.close();
  send(session, fields[k][2], n);
};
async function send(session, reg, n, expected) {
  const headers = { "X-DPS-Control": "1" };
  if (state.codeRequired) {
    const code = $("#webCode");
    if (!/^[0-9]{8}$/.test(code.value)) {
      code.focus();
      return;
    }
    headers["X-DPS-Code"] = code.value;
  }
  inFlight = true;
  render();
  try {
    const body = [session, reg, n];
    if (expected) body.push(expected.mv, expected.ma);
    if (reg === 3) body.push(expected.shape, expected.repeat);
    const r = await fetch("/api/control", {
      method: "POST",
      headers,
      body: body.join(","),
      signal: AbortSignal.timeout(1800),
    });
    if (r.status === 403 && state.codeRequired) {
      $("#webCode").value = "";
      $("#webCode").focus();
      lastError = t("Web-Code am Tab5 prüfen.", "Check the code on the Tab5.");
      errorUntil = Date.now() + 4000;
      return;
    }
    if (!r.ok) throw Error();
    errorUntil = 0;
  } catch {
    lastError = t(
      "Befehl nicht bestätigt. Gerätestatus prüfen.",
      "Command unconfirmed. Check device status.",
    );
    errorUntil = Date.now() + 3500;
  } finally {
    inFlight = false;
  }
}
function render() {
  const s = state,
    visible = s.online || (s.pc && s.seq),
    ready = s.online && !s.pc && !s.busy && !inFlight;
  if (s.pc && dialog.open) dialog.close();
  $("#access").hidden = !!s.pc || !s.codeRequired;
  if (s.online && !s.codeRequired) $("#webCode").value = "";
  $("#link").textContent = s.online
    ? (s.usb || "USB-A") +
      "  /  Auto " +
      (s.output ? s.mode : "–") +
      t("  /  Schutz ", "  /  Protection ") +
      s.fault
    : s.lost
      ? "Tablet offline"
      : s.usb || t("USB startet", "Starting USB");
  $("#link").style.setProperty(
    "--dot",
    s.online ? (s.fault === "OK" ? "var(--accent)" : "var(--red)") : "#99aec5",
  );
  metrics.forEach((o, k) => {
    const value = s[channels[k][2]];
    o.querySelector("strong").textContent = visible ? value.toFixed(channels[k][3]) : "–";
    const limit = [s.maxV / 1000, s.maxI / 1000, 150][k];
    o.querySelector("i").style.width =
      (visible && limit > 0 ? Math.min(100, Math.max(0, (value / limit) * 100)) : 0) + "%";
  });
  controls.forEach((o, k) => {
    const unit = " " + channels[k % 2][1];
    o.disabled = !ready;
    o.querySelector("b").textContent = visible ? fmt(k, s[fields[k][1]]) + unit : "–";
    o.querySelector("small").textContent = visible ? "Max. " + fmt(k, max(k, s)) + unit : "";
  });
  $("#on").disabled = !ready || !!s.output || !s.canEnable;
  $("#off").disabled = !!s.pc || !s.canDisable;
  $("#memory").disabled = !ready || s.presets?.length !== 6;
  $("#sine").disabled = !ready && !s.running;
  $("#sine").textContent = s.running ? t("Stopp", "Stop") : "Prog.";
  $("#sine").classList.toggle("danger", !!s.running);
  if (program.open) {
    if (s.pc || !s.online || programSession !== s.session || s.running) program.close();
    else checkProgram();
  }
  $("#modalOff").hidden = !s.canDisable || !s.output;
  renderScripts();
  $("#out").textContent = visible ? (s.output ? t("EIN", "ON") : t("AUS", "OFF")) : "–";
  $("#rate").textContent = frozen ? "Pause" : visible ? s.hz.toFixed(1) + " Hz" : "– Hz";
  $("#message").textContent =
    Date.now() < errorUntil
      ? lastError
      : s.message ||
        (!s.online
          ? (s.connection || t("Ausgangszustand unbekannt", "Output state unknown")) +
            (s.usbId && s.usbId !== "0000:0000" ? " · " + s.usbId : "")
          : s.fault !== "OK"
            ? t("Schutz aktiv. Netzteil prüfen.", "Protection active. Check supply.")
            : !s.output && !s.canEnable
              ? t("Sollwerte und Gerätegrenzen prüfen.", "Check setpoints and limits.")
              : "");
  if (s.waitingPin >= 0) $("#message").textContent += " · G" + s.waitingPin;
  document.querySelectorAll("dd").forEach((el, k) => {
    el.textContent = visible
      ? [
          s.input.toFixed(2) + " V",
          s.temp.toFixed(1) + " °C",
          s.ah.toFixed(4) + " Ah",
          s.wh.toFixed(4) + " Wh",
        ][k]
      : "–";
  });
  $("#csv").disabled = !samples.length;
  $("#info").textContent =
    "DPS 150 · USB-A" +
    (visible
      ? t(" · 115200 Baud · ", " · 115200 baud · ") + samples.length + t(" Messpunkte", " samples")
      : "");
}
