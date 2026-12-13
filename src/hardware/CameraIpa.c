// esp_ipa's prebuilt archive also exports these functions, backed by its
// test/dummy profile. Link wrappers from the application so camera setup uses
// the profile generated from the selected sensor's official tuning JSON.
// Include the build output rather than copying or maintaining tuning values.
#define esp_ipa_pipeline_get_config __wrap_esp_ipa_pipeline_get_config
#define esp_ipa_pipeline_enum_configs __wrap_esp_ipa_pipeline_enum_configs
#include "esp_video_ipa_config.c"
