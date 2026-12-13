"use strict";
const en = new URLSearchParams(location.search).get("lang") !== "de";
const t = (de, english) => (en ? english : de);
if (en) {
  document.documentElement.lang = "en";
  const toggle = document.querySelector("#language");
  toggle.textContent = "DE";
  toggle.href = "?lang=de";
  const labels = {
    "DPS 150 · Labornetzteil": "DPS 150 · Power supply",
    "Verbinde …": "Connecting …",
    Messwerte: "Measurements",
    Verlauf: "History",
    "Warte auf Messdaten": "Waiting for measurements",
    "Web-Code vom Tab5": "Tab5 web code",
    "Für Steuerbefehle den Code aus dem WLAN-Menü eingeben.":
      "Enter the code from Wi-Fi settings to send commands.",
    Ausgang: "Output",
    Ein: "On",
    Aus: "Off",
    Speicher: "Memory",
    Skripte: "Scripts",
    Eingang: "Input",
    Temperatur: "Temperature",
    Ladung: "Charge",
    Energie: "Energy",
    "CSV speichern": "Save CSV",
    "Neuer Wert": "New value",
    "Ausgang ausschalten": "Switch output off",
    Abbrechen: "Cancel",
    Setzen: "Set",
    Schließen: "Close",
    "Aktuelle Sollwerte": "Use setpoints",
    Signalform: "Waveform",
    Sinus: "Sine",
    Dreieck: "Triangle",
    Rechteck: "Square",
    "Rampe auf": "Ramp up",
    "Rampe ab": "Ramp down",
    "10 Stufen": "10 steps",
    Wiederholung: "Playback",
    Einmalig: "Once",
    Periodisch: "Repeat",
    Spannungsverlauf: "Voltage profile",
    "Frequenz in Hz": "Frequency in Hz",
    Frequenz: "Frequency",
    Speichern: "Save",
    Übernehmen: "Apply",
    "Als Skript bearbeiten": "Edit as script",
    Spannungsskripte: "Voltage scripts",
    Skriptbibliothek: "Script library",
    Neu: "New",
    Duplizieren: "Duplicate",
    "Name auf dem Tab5": "Name on Tab5",
    Skript: "Script",
    "Kurzreferenz und GPIO": "Quick reference and GPIO",
    Zurücksetzen: "Reset",
    "Auf Tab5 speichern": "Save on Tab5",
    Starten: "Run",
    "Spannung, Strom und Leistung über der Zeit": "Voltage, current and power over time",
  };
  // Only translate static markup. Script names, code and device data are user content.
  const nodes = document.createTreeWalker(document.documentElement, NodeFilter.SHOW_TEXT);
  while (nodes.nextNode()) {
    const node = nodes.currentNode;
    const value = node.textContent.trim();
    if (Object.hasOwn(labels, value)) node.textContent = labels[value];
  }
  for (const el of document.querySelectorAll("[aria-label]")) {
    if (labels[el.ariaLabel]) el.ariaLabel = labels[el.ariaLabel];
  }
}
