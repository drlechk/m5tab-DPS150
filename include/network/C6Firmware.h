#pragma once
#include "ui/Language.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <mutex>

namespace dps::c6 {
struct Version {
  uint32_t major = 0, minor = 0, patch = 0;
  bool known() const { return (major || minor || patch) && major < 256 && minor < 256 && patch < 256; }
  bool matches() const { return major == 3 && minor == 0 && patch == 7; }
};
constexpr const char* target = "3.0.7";
constexpr const char* key = "ota_3_0_7";
constexpr size_t imageSize = 1386048;
enum Record : uint8_t { Fresh, Checked, Requested, Attempt, Verified, Failed };
enum class Stage {
  Checking,
  Ready,
  Different,
  Unavailable,
  StorageError,
  Installing,
  Restart,
  Error,
  Success
};
struct Status {
  Version version;
  Stage stage = Stage::Checking;
  unsigned percent = 0;
  const char* error = "";
  bool updating() const { return stage == Stage::Installing || stage == Stage::Restart; }
};
class Monitor {
  std::mutex lock;
  Status value{};

 public:
  Status snapshot() {
    std::lock_guard guard(lock);
    return value;
  }
  void set(Status status) {
    std::lock_guard guard(lock);
    value = status;
  }
};
inline Monitor monitor;
void boot();
bool request();

// A single durable byte consumes the first-boot decision or the explicit
// manual request BEFORE OTA. Neither a rollback nor an interrupted write
// may turn into a second automatic attempt.
template <class Prefs>
Stage decide(Prefs& prefs, Version version) {
  const auto saved = prefs.isKey(key) ? prefs.getUChar(key, 0xff) : uint8_t(Fresh);
  if (saved > Failed) return Stage::StorageError;
  if (!version.known()) {
    if ((saved == Fresh || saved == Requested) && prefs.putUChar(key, Failed) != 1)
      return Stage::StorageError;
    return Stage::Unavailable;
  }
  if (saved == Requested || (saved == Fresh && !version.matches()))
    return prefs.putUChar(key, Attempt) == 1 ? Stage::Installing : Stage::StorageError;
  if (saved == Attempt) {
    if (prefs.putUChar(key, version.matches() ? Verified : Failed) != 1) return Stage::StorageError;
    return version.matches() ? Stage::Success : Stage::Error;
  }
  if (saved == Fresh && prefs.putUChar(key, Checked) != 1) return Stage::StorageError;
  if (saved == Failed) return Stage::Error;
  if (!version.matches()) return Stage::Different;
  return saved == Verified ? Stage::Success : Stage::Ready;
}

template <class Transport, class Report>
const char* transfer(Transport& driver, const uint8_t* image, size_t size, Report report) {
  if (!image || size != imageSize || image[0] != 0xe9 || image[12] != 13 || image[13] != 0)
    return de::badImage;
  if (!driver.begin()) return de::otaFailed;
  unsigned last = 0;
  for (size_t offset = 0; offset < size;) {
    const auto count = std::min<size_t>(1024, size - offset);
    if (!driver.write(image + offset, count)) return de::transferFailed;
    offset += count;
    const unsigned percent = offset * 99 / size;
    if (last != percent) report(last = percent);
  }
  if (!driver.end()) return de::checkFailed;
  if (!driver.activate()) return de::activateFailed;
  report(100);
  return nullptr;
}
}  // namespace dps::c6
