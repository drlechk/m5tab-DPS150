file(GLOB_RECURSE app_sources ${CMAKE_SOURCE_DIR}/src/*.cpp ${CMAKE_SOURCE_DIR}/src/*.c ${CMAKE_SOURCE_DIR}/src/*.S)
idf_component_register(SRCS ${app_sources} INCLUDE_DIRS ".")

# Ensure the generated SC202CS tuning is linked instead of the dummy profile
# embedded in esp_ipa's prebuilt archive. Its generation remains owned by IPA.
set(dps_ipa_build_dir "${CMAKE_BINARY_DIR}/esp-idf/espressif__esp_ipa")
target_include_directories(${COMPONENT_LIB} PRIVATE "${dps_ipa_build_dir}")
set_source_files_properties("${CMAKE_CURRENT_LIST_DIR}/hardware/CameraIpa.c"
    PROPERTIES OBJECT_DEPENDS "${dps_ipa_build_dir}/esp_video_ipa_config.c")
