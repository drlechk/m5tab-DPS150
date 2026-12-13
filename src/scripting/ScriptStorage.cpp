#include "App.h"
#include "Diagnostics.h"
#include "scripting/ScriptLibrary.h"
#include <esp_littlefs.h>

namespace dps {
void loadScripts() {
  esp_vfs_littlefs_conf_t config{};
  config.base_path = "/scripts";
  config.partition_label = "spiffs";  // Existing, previously unused data partition.
  auto fail = [](const char* reason, esp_err_t error) {
    scripts.unavailable(reason);
    diagnostics.printf("[SCRIPTS] %s (%s)\n", reason, esp_err_to_name(error));
  };
  auto result = esp_vfs_littlefs_register(&config);
  if (result != ESP_OK) {
    // Only initialize erased flash. Never reformat an unreadable volume.
    const auto* part =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, config.partition_label);
    if (!part) return fail("missing", result);
    if (result != ESP_FAIL) return fail("mount", result);
    uint8_t block[1024];
    for (size_t i = 0; i < part->size; i += sizeof(block)) {
      auto read = esp_partition_read(part, i, block, sizeof(block));
      if (read != ESP_OK) return fail("read", read);
      for (auto byte : block)
        if (byte != 0xff) return fail("nonempty", result);
    }
    config.format_if_mount_failed = true;
    result = esp_vfs_littlefs_register(&config);
    if (result != ESP_OK) return fail("initialize", result);
  }
  scripts.load(config.base_path);
}
}  // namespace dps
