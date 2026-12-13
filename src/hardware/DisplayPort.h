#pragma once
#include <lvgl.h>
#include <cstdint>

namespace dps::displayport {
// M5GFX initializes the panel; attach transfers exclusive framebuffer ownership
// to LVGL. Do not draw through M5.Display after a successful attach.
bool attach(lv_display_t* display);
struct Stats {
  uint32_t submitted, panelFrames, maxSubmitUs, maxWaitUs;
  uint32_t renders, maxRenderUs;
  uint64_t totalRenderUs;
};
Stats takeStats();
}  // namespace dps::displayport
