#include "App.h"
#include "hardware/DisplayPort.h"
#include "ui/DisplayLayout.h"
#include <Arduino.h>
#include "Diagnostics.h"
#include <M5Unified.h>
#include <Preferences.h>
#include <esp_heap_caps.h>

using namespace dps;
namespace {
void touch(lv_indev_t*, lv_indev_data_t* data) {
  const auto& point = M5.Touch.getDetail();
  data->state = point.isPressed() ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
  data->point.x = point.x;
  data->point.y = point.y;
}
void fail(const char* reason) {
  dps::diagnostics.println(reason);
  for (;;) delay(1000);
}
}  // namespace
bool dps::saveLanguage(bool useGerman) {
  Preferences prefs;
  return prefs.begin("dps-ui", false) && prefs.putBool("german", useGerman) == 1;
}

void setup() {
  Serial.setRxBufferSize(2048);
  Serial.setTxBufferSize(4096);
  Serial.begin(115200);
  // The HWCDC debug port shares the DPS writer task. Never hold up polling
  // or queued commands while the Mac has its serial monitor closed.
  Serial.setTxTimeoutMs(0);
  // Select the shared LEDC source before the backlight claims it (camera XCLK).
  if (!ledcSetClockSource(LEDC_USE_PLL_DIV_CLK)) dps::diagnostics.println("[WIFI-QR] LEDC clock unavailable");
  auto cfg = M5.config();
  cfg.external_display_value = 0;  // Leave Port A available to script GPIO.
  cfg.internal_imu = cfg.internal_mic = cfg.internal_spk = false;
  M5.begin(cfg);
  M5.Display.setRotation(0);
  M5.Display.setColorDepth(16);
  M5.Display.setSwapBytes(true);
  M5.Display.fillScreen(M5.Display.color565(8, 15, 23));
  M5.getIOExpander(0).digitalWrite(0, false);
  // Tab5 routes USB5V_EN through pin 3 on the second IO expander.
  bool usbPower = false;
  for (int attempt = 0; attempt < 3 && !usbPower; ++attempt) {
    usbPower = enableUsbPower(M5.getIOExpander(1));
    delay(10);
  }
  if (M5.Display.width() != display::width || M5.Display.height() != display::height)
    fail("Tab5 display missing");
  lv_init();
  constexpr size_t poolSize = 2 * 1024 * 1024;
  auto* pool = heap_caps_aligned_alloc(128, poolSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  auto* samples = static_cast<Sample*>(ps_malloc(2 * History * sizeof(Sample)));
  if (!samples || !pool || !lv_mem_add_pool(pool, poolSize)) fail("PSRAM unavailable");
  device.init(samples, scriptGpio);
  lv_tick_set_cb([]() -> uint32_t { return millis(); });
  auto* screen = lv_display_create(display::width, display::height);
  lv_display_set_color_format(screen, LV_COLOR_FORMAT_RGB565);
  if (!displayport::attach(screen)) fail("DSI framebuffer unavailable");
  auto* input = lv_indev_create();
  lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(input, touch);
  lv_indev_set_display(input, screen);
  lv_timer_set_period(lv_indev_get_read_timer(input), 8);
  {
    Preferences prefs;
    if (prefs.begin("dps-ui", true)) german = prefs.getBool("german", false);
  }
  showSplash();
  loadScripts();
  initUi(samples + History);
  startUsb(usbPower);
  startWeb();
}

void loop() {
  static uint32_t last = 0;
  static int battery = -1;
  M5.update();
  auto now = millis();
  if (now - last >= 1500) {
    last = now;
    battery = M5.Power.getBatteryVoltage() >= 4000 ? M5.Power.getBatteryLevel() : -1;
  }
  refreshUi(now, battery);
  lv_timer_handler();
  static uint32_t report = 0;
  if (now - report >= 5000) {
    auto stats = displayport::takeStats();
    dps::diagnostics.printf("[UI] %.1f fps, panel %.1f Hz, render avg %lu us max %lu us, wait max %lu us\n",
                            1000.f * stats.submitted / (now - report),
                            1000.f * stats.panelFrames / (now - report),
                            (unsigned long)(stats.totalRenderUs / std::max<uint32_t>(1, stats.renders)),
                            (unsigned long)stats.maxRenderUs, (unsigned long)stats.maxWaitUs);
    report = now;
  }
  delay(3);
}
