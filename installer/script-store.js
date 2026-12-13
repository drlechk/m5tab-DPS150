import { md5 } from "@noble/hashes/legacy.js";
import { bytesToHex } from "@noble/hashes/utils.js";
import { connectTab5 } from "./flash.js";

// The build checks these boundaries against the released ESP partition table.
const start = 0xe10000;
const size = 0x1e0000;
const digest = (data) => bytesToHex(md5(data));
const empty = new Uint8Array(size).fill(0xff);
const erased = digest(empty);

async function identify(loader, release) {
  await connectTab5(loader);
  const length = Number(release.length);
  if (
    !loader.IS_STUB ||
    !Number.isInteger(length) ||
    length < 1 ||
    length > 0x700000 ||
    (await loader.flashMd5sum(0x8000, 0xc00)) !== release.table
  )
    throw Error("The partition table or firmware differs from this release. Check the version and port.");
  // Keep the original web-installed 1.3.0 supported after the next release.
  const matches = (await loader.flashMd5sum(0x10000, length)) === release.app;
  if (
    !matches &&
    (release.table !== "b8e46913e7aec6adf046af9d6013c8d4" ||
      (await loader.flashMd5sum(0x10000, 4236704)) !== "d65db8dabfd22695d8565073d5b46c8c")
  )
    throw Error("Expected the current release or the official v1.3.0 firmware.");
  const board = await loader.chip.readMac(loader);
  if (!board || /^(:|0)+$/.test(board)) throw Error("Could not identify this board.");
  return { board, hash: await loader.flashMd5sum(start, size) };
}

function hasFilesystem(data) {
  // Both LittleFS metadata blocks contain the magic string. Protect even one surviving copy.
  return new TextDecoder().decode(data.subarray(0, 8192)).includes("littlefs");
}

export async function inspectStore(loader, release, progress) {
  const identity = await identify(loader, release);
  if (identity.hash === erased) return { kind: "empty" };
  const data = await loader.readFlash(start, size, (_, bytes) => progress(Math.floor((100 * bytes) / size)));
  if (data.length !== size || digest(data) !== identity.hash)
    throw Error("Could not verify the storage read. Reconnect and check again.");
  return { ...identity, data, kind: hasFilesystem(data) ? "protected" : "unknown" };
}

export async function verifyBackup(file, snapshot) {
  if (file.size !== size) throw Error("The backup has the wrong size.");
  const copy = new Uint8Array(await file.arrayBuffer());
  if (copy.length !== size || !copy.every((b, i) => b === snapshot.data[i]))
    throw Error("Backup verification failed. Save the backup again.");
}

export async function resetStore(loader, release, snapshot, backup, confirmed) {
  if (
    !confirmed ||
    snapshot.kind !== "unknown" ||
    snapshot.data.length !== size ||
    snapshot.hash === erased ||
    hasFilesystem(snapshot.data) ||
    digest(snapshot.data) !== snapshot.hash
  )
    throw Error("Storage is protected.");
  await verifyBackup(backup, snapshot);
  const current = await identify(loader, release);
  if (current.board !== snapshot.board || current.hash !== snapshot.hash)
    throw Error("The Tab5 or its data changed. Check storage again.");
  await loader.writeFlash({
    fileArray: [{ address: start, data: empty }],
    eraseAll: false,
    flashSize: "keep",
    flashMode: "keep",
    flashFreq: "keep",
    compress: true,
    calculateMD5Hash: digest,
  });
  if ((await loader.flashMd5sum(start, size)) !== erased)
    throw Error("Could not verify the reset. Keep the backup and check again.");
}
