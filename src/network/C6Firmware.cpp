#include "network/C6Firmware.h"
#include "control/Controller.h"
#include <Arduino.h>
#include "Diagnostics.h"
#include <Preferences.h>
#include <esp32-hal-hosted.h>
#include <mbedtls/sha256.h>

extern "C" const uint8_t hosted_firmware_start[], hosted_firmware_end[];

namespace dps::c6 {
namespace {
constexpr const char* storage = "dps-c6";
struct Hosted {
  bool begin() { return hostedBeginUpdate(); }
  bool write(const uint8_t* src, size_t count) {
    if (!hostedWriteUpdate(const_cast<uint8_t*>(src), count)) return false;
    vTaskDelay(1);
    return true;
  }
  bool end() { return hostedEndUpdate(); }
  bool activate() { return hostedActivateUpdate(); }
};
bool intact(const uint8_t* image, size_t size) {
  constexpr uint8_t hash[] = {0x63, 0x9f, 0x0c, 0x19, 0x0d, 0xf1, 0xad, 0x2a, 0x42, 0x8c, 0xe3,
                              0xb7, 0xd0, 0xc8, 0xb8, 0x80, 0x96, 0xa9, 0x14, 0xe8, 0xa7, 0x11,
                              0xa9, 0x96, 0x06, 0xdb, 0xdd, 0x98, 0x6e, 0xfa, 0xbe, 0xde};
  uint8_t digest[32];
  return size == imageSize && mbedtls_sha256(image, size, digest, 0) == 0 &&
         !memcmp(hash, digest, sizeof(hash));
}
}  // namespace

// Called on the radio task before association, AP and HTTP startup.
void boot() {
  Status s;
  if (hostedIsInitialized()) {
    auto& v = s.version;
    hostedGetSlaveVersion(&v.major, &v.minor, &v.patch);
    if (!v.known()) {
      hostedHasUpdate();  // refresh cached RPC version; its host comparison is NOT our target
      hostedGetSlaveVersion(&v.major, &v.minor, &v.patch);
    }
    const char* targetName = hostedGetSlaveTargetName();
    if (!targetName || strcmp(targetName, "esp32c6")) {
      dps::diagnostics.println("[C6] SDIO target not recognized");
      v = {};
    }
  }
  Preferences prefs;
  s.stage = prefs.begin(storage, false) ? decide(prefs, s.version) : Stage::StorageError;
  monitor.set(s);
  dps::diagnostics.printf("[C6] ESP-Hosted %lu.%lu.%lu target=%s stage=%u\n", (unsigned long)s.version.major,
                          (unsigned long)s.version.minor, (unsigned long)s.version.patch, target,
                          unsigned(s.stage));
  if (s.stage != Stage::Installing) return;
  Hosted driver;
  const auto size = uintptr_t(hosted_firmware_end) - uintptr_t(hosted_firmware_start);
  const char* failure = de::badHash;
  if (intact(hosted_firmware_start, size)) {
    failure = transfer(driver, hosted_firmware_start, size, [&](unsigned percent) {
      s.percent = percent;
      monitor.set(s);
      if (percent % 10 == 0) dps::diagnostics.printf("[C6] OTA %u%%\n", percent);
    });
  }
  if (failure) {
    prefs.putUChar(key, Failed);
    s.stage = Stage::Error;
    s.error = failure;
    monitor.set(s);
    dps::diagnostics.printf("[C6] %s\n", failure);
    return;
  }
  s.stage = Stage::Restart;
  monitor.set(s);
  dps::diagnostics.println("[C6] OTA complete, restarting for verification");
  delay(1500);
  ESP.restart();
}

bool request() {
  // Stage a deliberate manual reinstall for the next clean radio startup.
  const auto s = monitor.snapshot();
  if (s.updating() || s.stage == Stage::Checking || !device.reserveRestart()) return false;
  Preferences prefs;
  if (!prefs.begin(storage, false) || prefs.putUChar(key, Requested) != 1) {
    device.maintenance(false);
    return false;
  }
  prefs.end();
  monitor.set({s.version, Stage::Restart});
  ESP.restart();
  return true;
}
}  // namespace dps::c6
