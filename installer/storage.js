import { withLoader } from "./flash.js";
import { inspectStore, verifyBackup, resetStore } from "./script-store.js";

const $ = (id) => document.getElementById(id);
const release = document.querySelector("main").dataset;
const supported = window.isSecureContext && !!navigator.serial?.requestPort;
let busy = false,
  snapshot,
  backupHandle;

function lock(active) {
  busy = active;
  $("check").disabled = active || !supported;
  $("save").disabled = active || !window.showSaveFilePicker;
  $("consent").disabled = active;
  $("reset").disabled = active || !backupHandle || !$("consent").checked;
}
lock(false);
if (supported) $("state").textContent = "";
$("consent").onchange = () => lock(busy);
window.addEventListener("beforeunload", (event) => {
  if (busy) {
    event.preventDefault();
    event.returnValue = true;
  }
});

async function onTablet(operation) {
  const port = await navigator.serial.requestPort({
    filters: [{ usbVendorId: 0x303a, usbProductId: 0x1001 }],
  });
  return withLoader(port, async (loader) => {
    try {
      return await operation(loader);
    } finally {
      if (loader.IS_STUB) await loader.after("hard_reset");
    }
  });
}

function message(error) {
  if (error.name === "NotFoundError" || error.name === "AbortError") return "Cancelled. No changes made.";
  return error.message + " If the tablet stays in download mode, restart it.";
}

$("check").onclick = async () => {
  if (busy || !supported) return;
  lock(true);
  snapshot = backupHandle = undefined;
  $("backup").hidden = $("repair").hidden = true;
  $("consent").checked = false;
  $("saved").textContent = $("result").textContent = "";
  $("state").textContent = "Checking the board, firmware and partition table…";
  try {
    snapshot = await onTablet((loader) =>
      inspectStore(loader, release, (percent) => {
        $("state").textContent = "Reading script storage… " + percent + "%";
      }),
    );
    if (snapshot.kind === "empty") {
      $("state").textContent =
        "Storage is empty. The firmware should initialize it on restart. If the error persists, report this result. No reset is needed.";
      return;
    }
    $("state").textContent =
      snapshot.kind === "protected"
        ? "LittleFS signature detected. The reset is blocked to protect existing scripts. If saving still fails, keep a backup and report this result."
        : "Data found without a recognizable LittleFS header. This can prevent initialization. Check the editor after restart before deciding whether to reset.";
    $("backup").hidden = false;
    if (!window.showSaveFilePicker)
      $("saved").textContent = "Use desktop Chrome or Edge with file saving enabled.";
  } catch (error) {
    $("state").textContent = message(error);
  } finally {
    lock(false);
  }
};

$("save").onclick = async () => {
  if (busy || !snapshot?.data) return;
  lock(true);
  backupHandle = undefined;
  $("repair").hidden = true;
  $("consent").checked = false;
  $("result").textContent = "";
  try {
    const handle = await window.showSaveFilePicker({
      suggestedName: "Tab5-scripts-" + snapshot.hash.slice(0, 8) + ".bin",
    });
    const output = await handle.createWritable();
    await output.write(snapshot.data);
    await output.close();
    await verifyBackup(await handle.getFile(), snapshot);
    $("saved").textContent = "Backup verified. Keep this file in a safe place.";
    backupHandle = handle;
    $("repair").hidden = snapshot.kind !== "unknown";
  } catch (error) {
    $("saved").textContent = message(error);
  } finally {
    lock(false);
  }
};

$("reset").onclick = async () => {
  if (busy || !backupHandle || !$("consent").checked || snapshot?.kind !== "unknown") return;
  lock(true);
  $("result").textContent = "Rechecking the tablet and backup. Keep USB connected…";
  try {
    await onTablet(async (loader) =>
      resetStore(loader, release, snapshot, await backupHandle.getFile(), $("consent").checked),
    );
    $("backup").hidden = $("repair").hidden = true;
    snapshot = backupHandle = undefined;
    $("state").textContent =
      "Script partition reset and verified. After the Tab5 restarts, reload its web interface, open Scripts, duplicate a template and save it.";
    $("state").scrollIntoView({ block: "center" });
  } catch (error) {
    $("result").textContent = message(error);
  } finally {
    $("consent").checked = false;
    lock(false);
  }
};
