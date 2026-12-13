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

import { inspectStore, resetStore, verifyBackup } from "./script-store.js";
const storage = readFileSync("dist/storage.html", "utf8");
const release = Object.fromEntries(
  [...storage.matchAll(/data-(table|app|length)="([^"]+)"/g)].map((m) => [m[1], m[2]]),
);
const md5 = (data) => createHash("md5").update(data).digest("hex");
const start = 0xe10000,
  size = 0x1e0000;
function board() {
  const data = new Uint8Array(size).fill(255);
  data[size - 1] = 0; // Even one leftover byte prevents first-use initialization in 1.3.0.
  const loader = mock();
  loader.chip.readMac = async () => "00:11:22:33:44:55";
  return Object.assign(loader, {
    IS_STUB: true,
    data,
    async flashMd5sum(addr, count) {
      if (addr === start) {
        assert.equal(count, size);
        return md5(data);
      }
      assert([0x8000, 0x10000].includes(addr));
      return md5(bytes.subarray(addr, addr + count));
    },
    async readFlash(addr, count) {
      assert.equal(addr, start);
      assert.equal(count, size);
      return data.slice();
    },
    async writeFlash(options) {
      this.events.push("write");
      assert.equal(options.eraseAll, false);
      assert.equal(options.fileArray.length, 1);
      const file = options.fileArray[0];
      assert.equal(file.address, start);
      assert.equal(file.data.length, size);
      assert(file.data.every((b) => b === 255));
      assert.equal(options.calculateMD5Hash(file.data), md5(file.data));
      data.set(file.data);
    },
  });
}
test("read-only storage check and backed up reset stay within the script partition", async () => {
  const loader = board();
  const snapshot = await inspectStore(loader, release);
  assert.equal(snapshot.kind, "unknown");
  assert.deepEqual(loader.events, ["connect"]);
  const backup = new Blob([snapshot.data]);
  await verifyBackup(backup, snapshot);
  await resetStore(loader, release, snapshot, backup, true);
  assert.deepEqual(loader.events, ["connect", "connect", "write"]);
  assert.equal((await inspectStore(loader, release)).kind, "empty");
});
test("protect blank and recognizable LittleFS volumes, including a single surviving header", async () => {
  for (const offset of [-1, 8, 4104]) {
    const loader = board();
    loader.data.fill(255);
    if (offset >= 0) loader.data.set(Buffer.from("littlefs"), offset);
    const snapshot = await inspectStore(loader, release);
    assert.equal(snapshot.kind, offset < 0 ? "empty" : "protected");
    await assert.rejects(resetStore(loader, release, snapshot, new Blob([loader.data]), true), /protected/);
    assert.deepEqual(loader.events, ["connect"]);
  }
});
test("require exact release, matching board and data, verified backup and separate consent", async () => {
  const loader = board();
  const snapshot = await inspectStore(loader, release);
  const backup = new Blob([snapshot.data]);
  const reset = () => resetStore(loader, release, snapshot, backup, true);
  await assert.rejects(resetStore(loader, release, snapshot, backup, false), /protected/);
  for (const file of [new Blob(), new Blob([new Uint8Array(size)])])
    await assert.rejects(resetStore(loader, release, snapshot, file, true), /backup/i);
  await assert.rejects(inspectStore(loader, { ...release, table: "bad" }), /table/);
  const bad = board();
  bad.flashMd5sum = async (addr) => (addr === 0x8000 ? release.table : "bad");
  await assert.rejects(inspectStore(bad, release), /firmware/);
  const corrupt = board();
  corrupt.readFlash = async () => new Uint8Array(8);
  await assert.rejects(inspectStore(corrupt, release), /verify/);
  loader.data[0] = 0;
  await assert.rejects(reset(), /changed/);
  loader.data[0] = 255;
  loader.chip.readMac = async () => "11:22:33:44:55:66";
  await assert.rejects(reset(), /changed/);
  assert(!loader.events.includes("write"));
});
