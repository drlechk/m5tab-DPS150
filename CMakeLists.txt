cmake_minimum_required(VERSION 3.16.0)
set(PROJECT_VER "1.3.0")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(m5tab-dps150)
# Managed components have now been resolved. Fail before compiling the SDK if
# ESP-Hosted is incomplete or has an unexpected layout on a fresh checkout.
set(dps150_hosted_config_header "${CMAKE_CURRENT_LIST_DIR}/managed_components/espressif__esp_hosted/host/eh_host_config/include/eh_host_port_master_config.h")
if(NOT EXISTS "${dps150_hosted_config_header}")
    message(FATAL_ERROR "DPS 150 requires the ESP-Hosted 3.0.2 header at ${dps150_hosted_config_header}. The managed component is missing or incomplete. Check the component installation output above before retrying.")
endif()
# Select application optimization in IDF's late-bound component properties too.
# Removing -Os globally through build_unflags would also enlarge the separately
# built bootloader beyond its 0x2000..0x8000 flash region.
foreach(default_optimization -O0 -Og -O1 -O2 -Os -Oz)
    idf_build_replace_option_from_property(COMPILE_OPTIONS "${default_optimization}" "-O3")
endforeach()
if(NOT CONFIG_ESP_HOSTED_HOST_SDIO_RX_STREAMING_MODE OR
   CONFIG_ESP_HOSTED_HOST_SDIO_RX_NONE OR CONFIG_ESP_HOSTED_HOST_SDIO_RX_MAX_SIZE)
    message(FATAL_ERROR "DPS 150 requires streaming SDIO RX for both old and new C6 firmware. Use sdkconfig.defaults.")
endif()
execute_process(
    COMMAND "${PYTHON}" "${CMAKE_CURRENT_LIST_DIR}/scripts/patch_host_sdio_oom.py"
            "${CMAKE_CURRENT_LIST_DIR}"
    RESULT_VARIABLE patch_result)
if(NOT patch_result EQUAL 0)
    message(FATAL_ERROR "ESP-Hosted SDIO allocation fix failed")
endif()
execute_process(
    COMMAND "${PYTHON}" "${CMAKE_CURRENT_LIST_DIR}/scripts/patch_host_map_section.py"
            "${CMAKE_CURRENT_LIST_DIR}"
    RESULT_VARIABLE map_patch_result)
if(NOT map_patch_result EQUAL 0)
    message(FATAL_ERROR "ESP-Hosted descriptor section fix failed")
endif()
