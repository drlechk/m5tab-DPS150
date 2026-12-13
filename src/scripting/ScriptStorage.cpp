#include "App.h"
#include "scripting/ScriptLibrary.h"
#include <esp_littlefs.h>

namespace dps {
void loadScripts() {
  esp_vfs_littlefs_conf_t config{};
  config.base_path = "/scripts";
  config.partition_label = "spiffs";  // Existing, previously unused data partition.
  if (esp_vfs_littlefs_register(&config) != ESP_OK) {
    // Only initialize erased flash. Never reformat an unreadable volume.
    const auto* part =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, config.partition_label);
    if (!part) return;
    uint8_t block[1024];
    for (size_t i = 0; i < part->size; i += sizeof(block)) {
      if (esp_partition_read(part, i, block, sizeof(block)) != ESP_OK) return;
      for (auto byte : block)
        if (byte != 0xff) return;
    }
    config.format_if_mount_failed = true;
    if (esp_vfs_littlefs_register(&config) != ESP_OK) return;
  }
  scripts.load(config.base_path);
}
}  // namespace dps
