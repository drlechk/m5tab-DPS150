// Playwright intercepts every request. This test never contacts a power supply.
const { chromium } = require("playwright");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const { execFileSync } = require("node:child_process");
const html = execFileSync("python3", ["scripts/embed_web.py"]);
const store = fs.mkdtempSync(".pio/web-scripts-");
(async () => {
  const browser = await chromium.launch({ executablePath: process.env.CHROMIUM_PATH });
  try {
    const page = await browser.newPage({ viewport: { width: 1250, height: 890 } });
    page.setDefaultTimeout(3000);
    const errors = [],
      commands = [];
    let storageError = false,
      offline = false,
      reject = false;
    page.on("pageerror", (e) => errors.push(e.message));
    const s = {
      session: 9,
      usb: "USB verbunden",
      usbId: "2E3C:5740",
      connection: "DPS online",
      seq: 0,
      online: 1,
      busy: 0,
      running: 0,
      presets: Array.from({ length: 6 }, () => [5000, 1000]),
      message: "",
      mv: 3300,
      ma: 1000,
      ovp: 30000,
      ocp: 5100,
      maxV: 11750,
      maxI: 5000,
      output: 0,
      mode: "CV",
      fault: "OK",
      canEnable: 1,
      canDisable: 1,
      hz: 20,
      input: 11.95,
      temp: 27.5,
      ah: 0.0345,
      wh: 0.1139,
      v: 3.27,
      i: 0.588,
      w: 1.923,
    };
    await page.route("**/*", async (route) => {
      const req = route.request(),
        url = new URL(req.url());
      if (url.pathname === "/") return route.fulfill({ contentType: "text/html", body: html });
      if (url.pathname === "/api/scripts") {
        assert.equal(req.method(), "POST");
        assert.equal(req.headers()["x-dps-control"], "1");
        if (s.codeRequired && req.headers()["x-dps-code"] !== "12345678")
          return route.fulfill({ status: 403 });
        const input = req.postData().replace(/^run,9\n/, "run,1\n");
        const args = req.headers()["x-dps-language"] === "en" ? [store, "en"] : [store];
        const response = execFileSync(".pio/scripts", args, { input, encoding: "utf8" });
        const status = Number(response.slice(0, 3));
        if (input === "list" && storageError)
          return route.fulfill({
            json: { ...JSON.parse(response.slice(4)), writable: 0, storage: "nonempty" },
          });
        if (status === 202) s.running = s.busy = 1;
        return route.fulfill({ status, body: response.slice(4) });
      }
      if (url.pathname === "/api/control") {
        assert.equal(req.method(), "POST");
        assert.equal(req.headers()["x-dps-control"], "1");
        if (s.codeRequired && req.headers()["x-dps-code"] !== "12345678")
          return route.fulfill({ status: 403 });
        commands.push(req.postData());
        if (reject) return route.fulfill({ status: 409 });
        const [, reg, val, arg1, arg2] = req.postData().split(",").map(Number);
        if (reg === 1) s.presets[val - 1] = [arg1, arg2];
        if (reg === 2) [s.mv, s.ma] = s.presets[val - 1];
        if (reg === 3 || reg === 4) s.running = s.busy = +(reg === 3);
        if (reg === 219) s.output = val;
        if (reg === 193) s.mv = val;
        if (reg === 194) s.ma = val;
        return route.fulfill({ status: 202, body: "OK" });
      }
      if (offline) return route.abort();
      const samples = Array.from({ length: s.seq ? 2 : 300 }, () => {
        const k = s.seq++,
          i = 0.35 + 0.12 * Math.sin(k * 0.13) + (k % 120 > 60 ? 0.35 : 0);
        return [k * 50, 3.3 - 0.05 * i, i, 3.3 * i];
      });
      const english = req.headers()["x-dps-language"] === "en";
      return route.fulfill({ json: { ...s, usb: english ? "USB connected" : s.usb, samples } });
    });
    await page.goto("http://dps.invalid/");
    assert.equal(await page.getAttribute("html", "lang"), "en");
    assert.equal(await page.textContent("#language"), "DE");
    await page.click("#language");
    await page.waitForURL("**/?lang=de");
    assert.equal(await page.getAttribute("html", "lang"), "de");
    assert.equal(await page.textContent("#language"), "EN");
    await page.waitForSelector("#on:enabled");
    assert.match(await page.textContent("#link"), /USB verbunden/);
    await page.click("#on");
    assert(await page.isHidden("#slider"));
    assert.equal(commands.length, 0);
    await page.click("#apply");
    await page.waitForSelector("#on:disabled");
    assert.equal(commands[0], "9,219,1,3300,1000");
    await page.getByText("EIN", { exact: true }).first().waitFor();
    await page.screenshot({ path: ".pio/web.png", fullPage: true });
    assert.deepEqual(
      await page
        .locator(".metric strong")
        .evaluateAll((nodes) => nodes.map((node) => getComputedStyle(node).color)),
      ["rgb(255, 191, 105)", "rgb(81, 220, 204)", "rgb(182, 154, 255)"],
    );
    async function checkChart() {
      await page.waitForFunction(() => {
        const canvas = document.querySelector("canvas");
        return canvas.width === canvas.clientWidth && canvas.height === canvas.clientHeight;
      });
      const dimensions = await page.locator("canvas").evaluate((canvas) => {
        const box = canvas.getBoundingClientRect();
        const card = canvas.closest(".card");
        const ctx = canvas.getContext("2d");
        const column = ctx.getImageData(canvas.width - 1, 0, 1, canvas.height - 25).data;
        const row = ctx.getImageData(0, 0, canvas.width, 1).data;
        return {
          bottomGap:
            card.getBoundingClientRect().bottom -
            box.bottom -
            parseFloat(getComputedStyle(card).paddingBottom),
          width: canvas.width,
          height: canvas.height,
          firstAxis: row.findIndex((v, i) => i % 4 === 0 && v === 82) / 4,
          rightEdge: column.every((v, i) => v === [82, 113, 138, 255][i % 4]),
        };
      });
      assert(
        dimensions.bottomGap <= 2 &&
          dimensions.firstAxis > 0 &&
          dimensions.firstAxis < 60 &&
          dimensions.rightEdge,
        JSON.stringify(dimensions),
      );
      return dimensions;
    }
    const desktop = await checkChart();
    assert(desktop.height > 400);
    await page.setViewportSize({ width: 1600, height: 940 });
    const wide = await checkChart();
    assert(wide.width > desktop.width + 300);
    await page.setViewportSize({ width: 375, height: 812 });
    await checkChart();
    await page.screenshot({ path: ".pio/mobile.png", fullPage: true });
    assert(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
    await page.click("#off");
    await page.waitForSelector("#on:enabled");
    assert.equal(commands[1], "9,219,0");
    const value = page.getByLabel("Neuer Wert");
    const slider = page.locator("#slider");
    await page.click("#fields button:nth-child(3)");
    assert(await slider.isHidden());
    await page.click("#cancel");
    await page.click("#fields button:nth-child(2)");
    assert.equal(await slider.getAttribute("step"), "0.001");
    await slider.press("End");
    assert.equal(await value.inputValue(), "5.000");
    await slider.press("ArrowLeft");
    assert.equal(await value.inputValue(), "4.999");
    await page.click("#cancel");
    assert.equal(commands.length, 2);
    await page.click("#fields button:first-child");
    assert.equal(await slider.getAttribute("step"), "0.01");
    await slider.press("End");
    assert.equal(await value.inputValue(), "11.75");
    await value.fill("12.50");
    await page.click("#apply");
    assert.equal(commands.length, 2);
    await value.fill("5,25");
    assert.equal(await slider.inputValue(), "5.25");
    await page.screenshot({ path: ".pio/slider-mobile.png" });
    await page.click("#apply");
    await page.getByText("5.25 V", { exact: true }).waitFor();
    assert.equal(commands[2], "9,193,5250");
    await page.click("#fields button:nth-child(2)");
    await slider.press("ArrowRight");
    assert.equal(await value.inputValue(), "1.001");
    assert.equal(commands.length, 3);
    await page.click("#apply");
    await page.getByText("1.001 A", { exact: true }).waitFor();
    assert.equal(commands[3], "9,194,1001");
    await page.click("#memory");
    await page.click("#slots button:last-child");
    await page.fill("#a", "2.50");
    await page.fill("#b", "0.750");
    assert(await page.isDisabled("#run"));
    await page.screenshot({ path: ".pio/memory-web.png" });
    await page.click("#saveSlot");
    await page.waitForFunction(() => state.presets[5][0] === 2500);
    assert.equal(commands[4], "9,1,6,2500,750");
    await page.click("#memory");
    await page.click("#run");
    await page.getByText("2.50 V", { exact: true }).waitFor();
    assert.equal(commands[5], "9,2,6,2500,750");
    await page.click("#sine");
    assert(await page.isDisabled("#run"));
    await page.click("#closeProgram");
    await page.click("#on");
    await page.click("#apply");
    await page.getByText("EIN", { exact: true }).first().waitFor();
    await page.click("#sine");
    await page.fill("#freq", "1.5");
    assert(await page.isDisabled("#run"));
    await page.fill("#freq", "0.20");
    await page.fill("#a", "1.00");
    await page.fill("#b", "3.00");
    assert.equal(await page.inputValue("#playback"), "1");
    await page.selectOption("#playback", "0");
    await page.screenshot({ path: ".pio/sine-web.png" });
    await page.click("#run");
    await page.getByText("Stopp", { exact: true }).click();
    await page.getByText("Prog.", { exact: true }).first().waitFor();
    assert.deepEqual(commands.slice(7), ["9,3,1000,3000,200,0,0", "9,4,0"]);
    await page.click("#sine");
    await page.selectOption("#shape", { index: 3 });
    assert.match(await page.textContent("#timing"), /5.00 s/);
    await page.selectOption("#playback", "1");
    await page.click("#run");
    await page.getByText("Stopp", { exact: true }).click();
    await page.getByText("Prog.", { exact: true }).waitFor();
    assert.deepEqual(commands.slice(9), ["9,3,1000,3000,200,3,1", "9,4,0"]);
    await page.click("#openScripts");
    await page.waitForSelector("#scripts[open]");
    await page.waitForSelector("#runScript:enabled");
    assert.equal(await page.inputValue("#source"), "repeat\nsine 0.00 1.00 0.10");
    await page.click("#duplicate");
    await page.fill("#scriptName", "Test");
    await page.fill("#source", "hold 1 1\nwait 35 rising");
    await page.getByText(/Zeile 2/).waitFor();
    assert(await page.isDisabled("#runScript"));
    await page.fill("#source", "hold 1 1\nramp 1 3 2");
    await page.click("#saveScript");
    await page.getByText("Auf Tab5 gespeichert.").waitFor();
    await page.click("#closeScripts");
    await page.click("#openScripts");
    await page.waitForSelector("#scripts[open]");
    assert.equal(await page.inputValue("#scriptName"), "Test");
    await page.click("#runScript");
    await page.getByText("Stopp", { exact: true }).click();
    await page.getByText("Prog.", { exact: true }).waitFor();
    await page.click("#openScripts");
    await page.waitForSelector("#scripts[open]");
    page.once("dialog", (dialog) => dialog.accept());
    await page.click("#resetScript");
    await page.waitForFunction(() => document.querySelector("#source").value === "");
    await page.click("#closeScripts");
    assert(await page.isHidden("#access"));
    s.codeRequired = true;
    await page.waitForSelector("#webCode:visible");
    const before = commands.length;
    await page.click("#off");
    assert.equal(commands.length, before);
    await page.fill("#webCode", "00000000");
    await page.click("#off");
    await page.getByText("Web-Code am Tab5 prüfen.").waitFor();
    assert.equal(commands.length, before);
    await page.fill("#webCode", "12345678");
    await page.click("#off");
    await page.getByText("AUS", { exact: true }).first().waitFor();
    assert.equal(commands[before], "9,219,0");
    s.codeRequired = false;
    await page.waitForSelector("#webCode", { state: "hidden" });
    assert.equal(await page.inputValue("#webCode"), "");
    await page.click("#hold");
    await page.click("#tools button:first-child");
    await page.getByText("Weiter").click();
    Object.assign(s, { pc: 1, online: 0, busy: 1, message: "PC steuert das DPS.", canDisable: 0 });
    await page.getByText("PC steuert das DPS.").waitFor();
    assert.equal(await page.locator("strong").first().textContent(), "3.27");
    for (const id of ["#on", "#off", "#memory", "#sine"]) assert(await page.isDisabled(id));
    Object.assign(s, { pc: 0, busy: 0, message: "" });
    s.online = 0;
    s.usb = "USB getrennt";
    s.usbId = "0000:0000";
    s.connection = "Kein USB-Gerät erkannt";
    s.canDisable = 0;
    await page.getByText("USB getrennt").waitFor();
    await page.getByText("Kein USB-Gerät erkannt").waitFor();
    assert((await page.isDisabled("#on")) && (await page.isDisabled("#off")));
    s.online = 1;
    s.canDisable = 1;
    s.usb = "USB verbunden";
    await page.waitForSelector("#off:enabled");
    reject = true;
    await page.click("#off");
    await page.getByText(/Befehl nicht bestätigt/).waitFor();
    offline = true;
    await page.getByText("Tablet offline").waitFor();
    assert((await page.isDisabled("#on")) && (await page.isDisabled("#off")));
    offline = false;
    reject = false;
    Object.assign(s, {
      mv: 3300,
      ma: 1000,
      output: 1,
      seq: 0,
      presets: Array.from({ length: 6 }, () => [5000, 1000]),
    });
    await page.setViewportSize({ width: 1250, height: 890 });
    await page.goto("http://dps.invalid/?lang=en");
    await page.getByText("USB connected", { exact: false }).first().waitFor();
    await page.evaluate(() => document.fonts.ready);
    await page.screenshot({ path: ".pio/web-en.png", fullPage: true });
    await page.click("#openScripts");
    await page.waitForSelector("#scripts[open]");
    await page.click("#newScript");
    await page.click("#saveScript");
    await page.getByText("Saved on Tab5.").waitFor();
    await page.waitForSelector("#runScript:enabled");
    await page.locator("#scripts").screenshot({ path: ".pio/editor-en.png" });
    await page.setViewportSize({ width: 375, height: 812 });
    assert(await page.locator("#scripts").evaluate((el) => el.scrollWidth <= el.clientWidth));
    await page.click("#closeScripts");
    await page.screenshot({ path: ".pio/mobile-en.png", fullPage: true });
    await page.click("#sine");
    await page.selectOption("#shape", { index: 3 });
    await page.click("#toScript");
    await page.waitForSelector("#scripts[open]");
    assert.match(await page.inputValue("#source"), /^once\nrise /);
    await page.click("#closeScripts");
    storageError = true;
    await page.goto("http://dps.invalid/");
    await page.click("#openScripts");
    await page.getByText(/Existing data could not be opened/).waitFor();
    assert.equal(
      await page.getAttribute("#storageWarning a", "href"),
      "https://drlechk.github.io/m5tab-DPS150/storage.html",
    );
    await page.fill("#source", "hold 1 1");
    await page.waitForSelector("#runScript:enabled");
    assert(await page.isDisabled("#saveScript"));
    await page.fill("#source", "bogus");
    await page.getByText("Line 1 · Unknown command.").waitFor();
    assert(await page.isVisible("#storageWarning"));
    assert.deepEqual(errors, []);
    console.log("Browser tests passed.");
  } finally {
    fs.rmSync(store, { recursive: true });
    await browser.close();
  }
})().catch((err) => {
  console.error(err);
  process.exitCode = 1;
});
