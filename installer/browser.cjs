// The serial chooser is stubbed before page load. No USB device is accessed.
const { chromium } = require("playwright");
const assert = require("node:assert/strict");
const http = require("node:http");
const fs = require("node:fs");
const path = require("node:path");
(async () => {
  const server = http.createServer((req, res) => {
    const file = path.basename(req.url) || "index.html";
    const source = path.join(__dirname, "dist", file);
    if (!fs.existsSync(source)) {
      res.writeHead(404);
      res.end();
      return;
    }
    res.setHeader(
      "Content-Type",
      {
        js: "text/javascript",
        css: "text/css",
        html: "text/html",
        svg: "image/svg+xml",
        png: "image/png",
        woff2: "font/woff2",
      }[file.split(".").pop()] || "application/octet-stream",
    );
    res.end(fs.readFileSync(source));
  });
  await new Promise((resolve) => server.listen(0, "127.0.0.1", resolve));
  let browser;
  try {
    browser = await chromium.launch({ executablePath: process.env.CHROMIUM_PATH });
    const page = await browser.newPage({ viewport: { width: 1440, height: 940 } });
    const errors = [];
    page.on("pageerror", (e) => errors.push(e.message));
    await page.addInitScript(() =>
      Object.defineProperty(navigator, "serial", {
        value: {
          requestPort: async () => {
            throw new DOMException("cancelled", "NotFoundError");
          },
        },
      }),
    );
    await page.goto("http://127.0.0.1:" + server.address().port + "/");
    await page.evaluate(() => document.fonts.ready);
    const guide = page.locator("#guide");
    assert.equal(await guide.count(), 1);
    const chapters = guide.locator("details");
    assert.equal(await chapters.count(), 10);
    for (const width of [1440, 1024, 768, 390, 360]) {
      await page.setViewportSize({ width, height: 940 });
      assert(await page.locator('nav a[href="#guide"]').isVisible());
      assert(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
      if ([1440, 390].includes(width))
        await page.screenshot({ path: "../.pio/install-" + width + ".png", fullPage: true });
    }
    await page.click('nav a[href="#guide"]');
    await page.waitForURL("**/#guide");
    for (const chapter of await chapters.all()) {
      if (!(await chapter.evaluate((el) => el.open))) await chapter.locator("summary").click();
      const images = chapter.locator("[data-zoom]");
      assert((await images.count()) > 0);
      for (const button of await images.all()) {
        await button.click();
        await button.locator("img").evaluate((img) => img.decode());
        await page.locator("#zoom[open] img").evaluate((img) => img.decode());
        assert.equal(
          await page.getAttribute("#zoom img", "src"),
          await button.locator("img").getAttribute("src"),
        );
        await page.keyboard.press("Escape");
      }
      assert(await chapter.evaluate((el) => el.scrollWidth <= el.clientWidth));
      await chapter.locator("summary").click();
    }
    for (const name of ["web", "program", "editor", "scripts", "splash", "usb", "memory"]) {
      await page.click("[data-shot=" + name + "]");
      await page.locator("#shot").evaluate((img) => img.decode());
      assert.equal(await page.getAttribute("#shot", "src"), name + ".png");
    }
    assert.equal(await page.getAttribute(".product", "href"), "https://www.fnirsi.com/products/dps-150");
    await page.click("[data-shot=program]");
    await page.click("#featured");
    await page.waitForSelector("#zoom[open]");
    await page.keyboard.press("Escape");
    await page.click(".hero [data-open]");
    assert(await page.isDisabled("#connect"));
    await page.check("#agree");
    await page.click("#connect");
    await page.getByText(/No port selected/).waitFor();
    assert(await page.isDisabled("#connect"));
    await page.keyboard.press("Escape");
    const unsupported = await browser.newPage();
    await unsupported.addInitScript(() => Object.defineProperty(navigator, "serial", { value: undefined }));
    await unsupported.goto(page.url());
    await unsupported.click(".hero [data-open]");
    await unsupported.getByText(/Web Serial is unavailable/).waitFor();
    await page.click("a[href='storage.html']");
    await page.waitForSelector("#check:enabled");
    assert(await page.isHidden("#repair"));
    await page.click("#check");
    await page.getByText(/Cancelled/).waitFor();
    assert(await page.isHidden("#backup"));
    assert(await page.isDisabled("#reset"));
    assert(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
    await page.setViewportSize({ width: 1250, height: 940 });
    await page.screenshot({ path: "../.pio/store-check.png" });
    await unsupported.goto(page.url());
    assert(await unsupported.isDisabled("#check"));
    assert.deepEqual(errors, []);
    console.log(
      "Landing page, responsive views, gallery, consent, cancellation and unsupported browser passed",
    );
  } finally {
    await browser?.close();
    server.close();
  }
})().catch((err) => {
  console.error(err);
  process.exitCode = 1;
});
