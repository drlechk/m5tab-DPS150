#include "hardware/DisplayPort.h"
#include "ui/DisplayLayout.h"
#include <esp_attr.h>
#include <esp_lcd_mipi_dsi.h>
#include <esp_lcd_panel_ops.h>
#include <esp_timer.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <algorithm>
#include <atomic>

namespace {
esp_lcd_panel_handle_t panel = nullptr;
int panelCore = -1;
// ISR state must live in internal RAM, even when the default heap is PSRAM.
DRAM_ATTR StaticSemaphore_t frameSemaphoreStorage;
DRAM_ATTR SemaphoreHandle_t frameSemaphore = nullptr;
DRAM_ATTR std::atomic<uint32_t> frameSequence{0};
static_assert(std::atomic<uint32_t>::is_always_lock_free);
uint32_t pendingAfter = 0, lastPanelSequence = 0;
bool pending = false;
dps::displayport::Stats stats{};
int64_t renderStarted = 0;
void renderTiming(lv_event_t* event) {
  if (lv_event_get_code(event) == LV_EVENT_RENDER_START)
    renderStarted = esp_timer_get_time();
  else if (lv_event_get_code(event) == LV_EVENT_RENDER_READY) {
    const auto elapsed = uint32_t(esp_timer_get_time() - renderStarted);
    ++stats.renders;
    stats.totalRenderUs += elapsed;
    stats.maxRenderUs = std::max(stats.maxRenderUs, elapsed);
  }
}

bool IRAM_ATTR frameComplete(esp_lcd_panel_handle_t, esp_lcd_dpi_panel_event_data_t*, void*) {
  frameSequence.fetch_add(1, std::memory_order_release);
  BaseType_t wake = pdFALSE;
  xSemaphoreGiveFromISR(frameSemaphore, &wake);
  return wake == pdTRUE;
}

void waitForFrame(lv_display_t*) {
  if (!pending) return;
  const int64_t start = esp_timer_get_time();
  // A token can predate the submitted frame. Only a NEW completion permits
  // LVGL to reuse the previous scanout buffer. Unsigned comparison wraps safely.
  while (frameSequence.load(std::memory_order_acquire) == pendingAfter) {
    if (xSemaphoreTake(frameSemaphore, pdMS_TO_TICKS(1000)) != pdTRUE) {
      // Fail closed if the panel stops: releasing the buffer would tear again.
      ESP_LOGE("display", "DSI frame completion missing; keeping scanout protected");
    }
  }
  pending = false;
  stats.maxWaitUs = std::max(stats.maxWaitUs, uint32_t(esp_timer_get_time() - start));
}

void flush(lv_display_t* display, const lv_area_t*, uint8_t* pixels) {
  if (!lv_display_flush_is_last(display)) {
    lv_display_flush_ready(display);
    return;
  }
  const int64_t start = esp_timer_get_time();
  // Owned DPI framebuffer: this performs cache write-back and selects the next
  // scanout address, without a pixel copy. on_color_trans_done fires immediately
  // here and MUST NOT release the old scanout buffer.
  while (esp_lcd_panel_draw_bitmap(panel, 0, 0, dps::display::width, dps::display::height, pixels) !=
         ESP_OK) {
    ESP_LOGE("display", "DSI frame submission failed; retrying with buffers protected");
    vTaskDelay(pdMS_TO_TICKS(100));
  }
  // Sample AFTER submission. A stale semaphore, or an interrupt just before
  // draw_bitmap changed the address, must not be mistaken for this flip.
  // DMA ISR and LVGL are on the same core (checked in attach), so an old ISR
  // cannot finish in parallel after this snapshot.
  pendingAfter = frameSequence.load(std::memory_order_acquire);
  pending = true;
  ++stats.submitted;
  stats.maxSubmitUs = std::max(stats.maxSubmitUs, uint32_t(esp_timer_get_time() - start));
  // LVGL waits through flush_wait_cb before syncing or reusing either buffer.
}
}  // namespace

// M5GFX 0.3.0 exposes neither num_fbs nor the DPI handle. Intercept ONLY the
// native RGB565 panel creation via the public IDF API. All timings/flags remain
// M5GFX's. This avoids casts into private panel state and edits to dependencies.
extern "C" esp_err_t __real_esp_lcd_new_panel_dpi(esp_lcd_dsi_bus_handle_t, const esp_lcd_dpi_panel_config_t*,
                                                  esp_lcd_panel_handle_t*);
extern "C" esp_err_t __wrap_esp_lcd_new_panel_dpi(esp_lcd_dsi_bus_handle_t bus,
                                                  const esp_lcd_dpi_panel_config_t* config,
                                                  esp_lcd_panel_handle_t* result) {
  if (!config || !result || config->video_timing.h_size != dps::display::width ||
      config->video_timing.v_size != dps::display::height ||
      config->pixel_format != LCD_COLOR_PIXEL_FORMAT_RGB565)
    return __real_esp_lcd_new_panel_dpi(bus, config, result);
  auto buffered = *config;
  buffered.num_fbs = 2;
  const auto error = __real_esp_lcd_new_panel_dpi(bus, &buffered, result);
  if (error == ESP_OK) {
    panel = *result;
    panelCore = xPortGetCoreID();
  }
  return error;
}

namespace dps::displayport {
bool attach(lv_display_t* display) {
  if (!panel || panelCore != xPortGetCoreID()) return false;
  void* front = nullptr;
  void* back = nullptr;
  if (esp_lcd_dpi_panel_get_frame_buffer(panel, 2, &front, &back) != ESP_OK || !front || !back ||
      front == back)
    return false;
  frameSemaphore = xSemaphoreCreateBinaryStatic(&frameSemaphoreStorage);
  esp_lcd_dpi_panel_event_callbacks_t callbacks{};
  callbacks.on_frame_buf_complete = frameComplete;
  if (esp_lcd_dpi_panel_register_event_callbacks(panel, &callbacks, nullptr) != ESP_OK) return false;
  if (xSemaphoreTake(frameSemaphore, pdMS_TO_TICKS(100)) != pdTRUE) {
    callbacks.on_frame_buf_complete = nullptr;
    esp_lcd_dpi_panel_register_event_callbacks(panel, &callbacks, nullptr);
    ESP_LOGE("display", "DSI frame completion unavailable");
    return false;
  }
  lastPanelSequence = frameSequence.load(std::memory_order_acquire);
  // IDF starts scanning fb[0]. LVGL's FIRST draw must therefore use fb[1].
  lv_display_set_buffers(display, back, front, display::width * display::height * 2,
                         LV_DISPLAY_RENDER_MODE_DIRECT);
  lv_display_set_flush_cb(display, flush);
  lv_display_set_flush_wait_cb(display, waitForFrame);
  lv_display_add_event_cb(display, renderTiming, LV_EVENT_RENDER_START, nullptr);
  lv_display_add_event_cb(display, renderTiming, LV_EVENT_RENDER_READY, nullptr);
  return true;
}
Stats takeStats() {
  const uint32_t sequence = frameSequence.load(std::memory_order_acquire);
  stats.panelFrames = sequence - lastPanelSequence;
  lastPanelSequence = sequence;
  const auto result = stats;
  stats = {};
  return result;
}
}  // namespace dps::displayport
