import { install } from "./flash.js";

const $ = (selector) => document.querySelector(selector);
const popup = $("#installer");
const zoom = $("#zoom");
const connect = $("#connect");
const agree = $("#agree");
const state = $("#state");
const progress = $("progress");
const supported = window.isSecureContext && !!navigator.serial?.requestPort;
let busy = false;

for (const tab of document.querySelectorAll("[data-shot]")) {
  tab.onclick = () => {
    for (const other of document.querySelectorAll("[data-shot]")) {
      other.setAttribute("aria-pressed", String(other === tab));
    }
    $("#shot").src = tab.dataset.shot + ".png";
    $("#shot").alt = tab.querySelector("span").firstChild.textContent;
    $("#featured").dataset.zoom = tab.dataset.shot;
  };
}
for (const target of document.querySelectorAll("[data-zoom]")) {
  target.onclick = () => {
    $("#zoom img").src = target.dataset.zoom + ".png";
    $("#zoom img").alt = target.querySelector("img").alt;
    zoom.showModal();
  };
}
zoom.onclick = () => zoom.close();

function showStatus(message, percent) {
  progress.hidden = percent == null;
  if (!progress.hidden) progress.value = percent;
  state.textContent = message + (progress.hidden ? "" : " " + percent + "%");
}

for (const start of document.querySelectorAll("[data-open]")) {
  start.onclick = () => {
    agree.checked = false;
    connect.disabled = true;
    connect.hidden = $("#consent").hidden = !supported;
    showStatus(
      supported
        ? ""
        : "Web Serial is unavailable. Use desktop Chrome or Edge over HTTPS, or follow the manual installation instructions.",
    );
    popup.showModal();
  };
}
popup.querySelector(".close").onclick = () => {
  if (!busy) popup.close();
};
popup.oncancel = (event) => {
  if (busy) event.preventDefault();
};
agree.onchange = () => {
  connect.disabled = busy || !agree.checked;
};
window.addEventListener("beforeunload", (event) => {
  if (busy) {
    event.preventDefault();
    event.returnValue = true;
  }
});

connect.onclick = async () => {
  if (busy || !agree.checked || !supported) return;
  busy = true;
  agree.disabled = connect.disabled = true;
  popup.querySelector(".close").hidden = popup.querySelector(".link").hidden = true;
  try {
    const port = await navigator.serial.requestPort({
      filters: [{ usbVendorId: 0x303a, usbProductId: 0x1001 }],
    });
    await install(port, popup.dataset, showStatus);
    showStatus("Firmware verified. Keep the Tab5 powered while it restarts and checks the C6 firmware.", 100);
    connect.hidden = $("#consent").hidden = true;
  } catch (error) {
    showStatus(
      error.name === "NotFoundError"
        ? "No port selected. Choose the Tab5 to try again."
        : "Install stopped. " +
            error.message +
            " Close other serial tools and reconnect the tablet before retrying.",
    );
  } finally {
    busy = false;
    agree.checked = agree.disabled = false;
    popup.querySelector(".close").hidden = popup.querySelector(".link").hidden = false;
  }
};

$("#copy-script").onclick = async function () {
  const code = $("#example-code");
  try {
    await navigator.clipboard.writeText(code.textContent);
    this.textContent = "Copied";
  } catch {
    const selection = window.getSelection();
    selection.selectAllChildren(code);
    this.textContent = "Select and copy";
  }
  setTimeout(() => {
    this.textContent = "Copy script";
  }, 2200);
};
