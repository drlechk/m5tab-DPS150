#pragma once

#include "sdkconfig.h"

// ESP-Hosted 3.x applies this header per component through CMake. The
// pioarduino hybrid pass recompiles those sources with SCons, so carry the
// same configuration across. Keep the separate bootloader build untouched.
#ifdef CONFIG_ESP_HOSTED_HOST
// Resolve from this file, not from global -I flags that the hybrid Windows
// build may reparse or omit for unrelated IDF components (e.g. app_trace).
#include "../managed_components/espressif__esp_hosted/host/eh_host_config/include/eh_host_port_master_config.h"
#if !defined(CONFIG_ESP_HOSTED_HOST_SDIO_RX_STREAMING_MODE) || \
    EH_HOST_PORT_SDIO_HOST_RX_MODE != EH_HOST_PORT_SDIO_HOST_STREAMING_MODE
#error \
    "DPS 150 needs streaming SDIO RX to support both streaming and packet C6 firmware. Use sdkconfig.defaults."
#endif
#if CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL != 256 || CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL != 65536 || \
    !defined(CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP) || !defined(CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC)
#error "DPS 150 needs the PSRAM/DMA memory policy from sdkconfig.defaults."
#endif
#endif
