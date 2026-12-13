#pragma once
#include <esp_idf_version.h>

// LVGL 9.6's PPA cache handlers use the IDF 6 address-based cache query.
// Provide that query for our pinned IDF 5.5.5 using the same HAL lookup that
// esp_cache_msync itself uses. In particular, P4 PSRAM uses L2 (128 bytes),
// not the 64-byte L1 alignment. Leave vendor sources unchanged.
#if ESP_IDF_VERSION < ESP_IDF_VERSION_VAL(6, 0, 0)
#include <stddef.h>
#include <stdint.h>
#include <hal/cache_hal.h>
static inline size_t dps_cache_line_size_by_addr(const void* address) {
  uint32_t level = 0, id = 0;
  if (!cache_hal_vaddr_to_cache_level_id((uint32_t)(uintptr_t)address, 1, &level, &id)) return 0;
  return cache_hal_get_cache_line_size(level, CACHE_TYPE_DATA);
}
#define esp_cache_get_line_size_by_addr dps_cache_line_size_by_addr
#endif
