import { ESPLoader, Transport } from "esptool-js";
import { md5 } from "@noble/hashes/legacy.js";
import { bytesToHex } from "@noble/hashes/utils.js";

export async function verifyImage(bytes, hash, version) {
  const digest = bytesToHex(new Uint8Array(await crypto.subtle.digest("SHA-256", bytes)));
  if (digest !== hash) throw Error("Download failed the SHA-256 check. Reload the page and try again.");
  const name = new TextDecoder().decode(bytes.slice(0x10030, 0x10050)).split("\0")[0];
  if (
    name !== version ||
    bytes.length > 0x710000 ||
    [0x2000, 0x10000].some((i) => bytes[i] !== 0xe9 || bytes[i + 12] !== 18 || bytes[i + 13] !== 0)
  )
    throw Error("The release does not match the Tab5 firmware.");
}

export async function connectTab5(loader) {
  await loader.main();
  if (loader.chip.CHIP_NAME !== "ESP32-P4" || loader.secureDownloadMode)
    throw Error("Expected a standard ESP32-P4. Check the selected USB port.");
  const info = await loader.getSecurityInfo();
  if (info.chipId !== 18 || info.flashCryptCnt || info.parsedFlags.SECURE_BOOT_EN)
    throw Error("This installer requires a standard Tab5 without secure boot or flash encryption.");
  if ((await loader.detectFlashSize()) !== "16MB")
    throw Error("Expected a 16 MB Tab5. No firmware was written.");
}

export async function writeImage(loader, bytes, progress) {
  await connectTab5(loader);
  await loader.writeFlash({
    fileArray: [{ address: 0, data: bytes }],
    eraseAll: false,
    flashSize: "keep",
    flashMode: "keep",
    flashFreq: "keep",
    compress: true,
    calculateMD5Hash: (image) => bytesToHex(md5(image)),
    reportProgress: (_index, written, total) => {
      const percent = Math.floor((written / total) * 100);
      progress(percent >= 100 ? "Verifying flash…" : "Writing firmware…", Math.min(99, percent));
    },
  });
  progress("Restarting Tab5…", 99);
  await loader.after("hard_reset");
}

export async function install(port, release, progress) {
  progress("Checking the release image…", 0);
  const response = await fetch(release.file, { cache: "no-cache" });
  if (!response.ok) throw Error("Could not download the firmware. Please try again.");
  const data = new Uint8Array(await response.arrayBuffer());
  await verifyImage(data, release.hash, release.version);
  progress("Connecting to the ESP32-P4…", 0);
  return withLoader(port, (loader) => writeImage(loader, data, progress));
}

export async function withLoader(port, operation) {
  const transport = new Transport(port, false);
  const loader = new ESPLoader({
    transport,
    baudrate: 115200,
    romBaudrate: 115200,
    debugLogging: false,
    terminal: { clean() {}, write() {}, writeLine() {} },
  });
  try {
    return await operation(loader);
  } finally {
    await transport.disconnect().catch(() => {});
  }
}
