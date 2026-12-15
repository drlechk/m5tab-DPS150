import { build } from "esbuild";
import { createHash } from "node:crypto";
import {
  readFileSync as read,
  writeFileSync as write,
  mkdirSync,
  cpSync,
  readdirSync,
  rmSync,
} from "node:fs";
import { join } from "node:path";
import { fileURLToPath } from "node:url";

process.chdir(fileURLToPath(new URL(".", import.meta.url)));
const tag = process.env.RELEASE_TAG;
if (!/^v\d+\.\d+\.\d+$/.test(tag)) throw Error("Set RELEASE_TAG to a stable version tag");
const version = tag.slice(1);
const source = process.env.RELEASE_DIR || "../.pio/release";
const file = "DPS-150-Tab5-" + version + ".factory.bin";
const data = read(join(source, file));
const hash = createHash("sha256").update(data).digest("hex");
if (
  !read(join(source, "SHA256SUMS"), "utf8")
    .split(/\r?\n/)
    .includes(hash + "  " + file)
)
  throw Error("Released factory image does not match SHA256SUMS");
for (const offset of [0x2000, 0x10000]) {
  if (data[offset] !== 0xe9 || data.readUInt16LE(offset + 12) !== 18)
    throw Error("Expected an ESP32-P4 image");
}
if (data.subarray(0x10030, 0x10050).toString().split("\0")[0] !== version || data.length > 0x710000)
  throw Error("Image version or size mismatch");

rmSync("dist", { recursive: true, force: true });
mkdirSync("dist");
write("dist/" + file, data);
const values = { tag, version, file, hash, size: (data.length / 1048576).toFixed(2) };
const template = read("index.html", "utf8").replace(/\{\{(\w+)\}\}/g, (_, key) => {
  if (!(key in values)) throw Error("Unknown placeholder " + key);
  return values[key];
});
write("dist/index.html", template);
// The recovery tool may only target the script partition in this exact release layout.
const table = data.subarray(0x8000, 0x8c00);
if (
  table.subarray(0x80, 0xa0).toString("hex") !==
  "aa5001820000e10000001e007370696666730000000000000000000000000000"
)
  throw Error("Review script storage bounds for the new partition layout");
const md5 = (bytes) => createHash("md5").update(bytes).digest("hex");
write(
  "dist/storage.html",
  read("storage.html", "utf8")
    .replaceAll("{{tag}}", tag)
    .replace("{{table}}", md5(table))
    .replace("{{app}}", md5(data.subarray(0x10000)))
    .replace("{{length}}", String(data.length - 0x10000)),
);
write("dist/SHA256SUMS", hash + "  " + file + "\n");
for (const name of [
  "tablet",
  "program",
  "web",
  "memory",
  "usb",
  "splash",
  "editor",
  "scripts",
  "offline",
  "current-limit",
  "voltage",
  "confirm",
  "save",
  "access-point",
  "client",
  "mobile",
  "bridge",
  "pc-control",
])
  cpSync("../docs/screenshots/" + name + ".png", "dist/" + name + ".png");
cpSync("../LICENSE", "dist/LICENSE.txt");
cpSync("style.css", "dist/style.css");
cpSync("mark.svg", "dist/mark.svg");
cpSync("buy-me-a-coffee.png", "dist/buy-me-a-coffee.png");
cpSync(
  "node_modules/@fontsource-variable/manrope/files/manrope-latin-wght-normal.woff2",
  "dist/manrope.woff2",
);
cpSync(
  "node_modules/@fontsource/ibm-plex-mono/files/ibm-plex-mono-latin-500-normal.woff2",
  "dist/mono.woff2",
);
const notices = [
  "@fontsource-variable/manrope",
  "@fontsource/ibm-plex-mono",
  "esptool-js",
  "@noble/hashes",
  "pako",
  "atob-lite",
].map((pkg) => {
  const dir = join("node_modules", pkg);
  const license = readdirSync(dir).find((f) => /^license(\.md|\.txt)?$/i.test(f));
  return pkg + "\n\n" + read(join(dir, license), "utf8");
});
write("dist/third-party.txt", notices.join("\n\n"));
await build({
  entryPoints: { install: "main.js", storage: "storage.js" },
  outdir: "dist",
  bundle: true,
  minify: true,
  target: "es2022",
  format: "esm",
  legalComments: "inline",
});
console.log("Prepared", tag, file, hash);
