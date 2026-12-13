import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { createHash } from "node:crypto";
import { writeImage, verifyImage } from "./flash.js";

const page = readFileSync("dist/index.html", "utf8");
const { file, hash, version } = Object.fromEntries(
  [...page.matchAll(/data-(file|hash|version)="([^"]+)"/g)].map((m) => [m[1], m[2]]),
);
const bytes = new Uint8Array(readFileSync("dist/" + file));
test("only accept the exact release and target", async () => {
  await verifyImage(bytes, hash, version);
  await assert.rejects(verifyImage(bytes.subarray(1), hash, version), /SHA-256/);
  await assert.rejects(verifyImage(bytes, hash, "0.0.0"), /match/);
});
function mock() {
  const events = [];
  return {
    events,
    chip: { CHIP_NAME: "ESP32-P4" },
    async main() {
      events.push("connect");
    },
    async getSecurityInfo() {
      return { chipId: 18, flashCryptCnt: 0, parsedFlags: { SECURE_BOOT_EN: false } };
    },
    async detectFlashSize() {
      return "16MB";
    },
    async writeFlash(options) {
      events.push("write");
      assert.equal(options.fileArray.length, 1);
      assert.equal(options.fileArray[0].address, 0);
      assert.equal(options.fileArray[0].data, bytes);
      assert.equal(options.eraseAll, false);
      assert.equal(options.calculateMD5Hash(bytes), createHash("md5").update(bytes).digest("hex"));
      options.reportProgress(0, bytes.length, bytes.length);
    },
    async after(mode) {
      events.push(mode);
    },
  };
}
test("a supported board writes one image and resets after verification", async () => {
  const loader = mock();
  await writeImage(loader, bytes, () => {});
  assert.deepEqual(loader.events, ["connect", "write", "hard_reset"]);
});
test("unsupported targets stop before writing", async () => {
  for (const change of [
    { chip: { CHIP_NAME: "ESP32-S3" } },
    { secureDownloadMode: true },
    { detectFlashSize: () => "4MB" },
    { getSecurityInfo: () => ({ chipId: 18, flashCryptCnt: 1 }) },
  ]) {
    const loader = Object.assign(mock(), change);
    await assert.rejects(writeImage(loader, bytes, () => {}));
    assert.deepEqual(loader.events, ["connect"]);
  }
});
test("esptool includes stubs for both P4 revision families", async () => {
  const { getStubJsonByChipName } = await import("esptool-js");
  for (const rev of [103, 300]) {
    const stub = await getStubJsonByChipName("ESP32-P4", rev);
    assert(stub.decodedText.length > 0 && stub.decodedData.length > 0);
  }
});
