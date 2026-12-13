#include "network/C6Firmware.h"
#include <cassert>
#include <fstream>
#include <vector>
#include <iostream>

using namespace dps::c6;
struct Nvs {
  int stored = -1;
  bool writable = true;
  bool isKey(const char*) { return stored >= 0; }
  uint8_t getUChar(const char*, uint8_t) { return stored; }
  size_t putUChar(const char*, uint8_t value) {
    if (!writable) return 0;
    stored = value;
    return 1;
  }
};
struct Mock {
  std::vector<uint8_t> bytes;
  int failure = 0;
  bool activated = false;
  bool begin() { return failure != 1; }
  bool write(const uint8_t* src, size_t count) {
    assert(count <= 1024);
    if (failure == 2 && !bytes.empty()) return false;
    bytes.insert(bytes.end(), src, src + count);
    return true;
  }
  bool end() { return failure != 3; }
  bool activate() { return activated = failure != 4; }
};
int main() {
  const Version exact{3, 0, 7}, old{1, 1, 0};
  Nvs p;
  assert(decide(p, exact) == Stage::Ready && p.stored == Checked);
  assert(decide(p, old) == Stage::Different);  // first boot already checked
  for (auto v : {old, Version{3, 0, 6}, Version{3, 0, 8}, Version{3, 1, 7}, Version{2, 0, 7}}) {
    Nvs n;
    assert(decide(n, v) == Stage::Installing && n.stored == Attempt);
    assert(decide(n, v) == Stage::Error && decide(n, v) == Stage::Error);  // no restart loop
    n.stored = Requested;
    assert(decide(n, v) == Stage::Installing);
    assert(decide(n, exact) == Stage::Success && n.stored == Verified);
    assert(decide(n, exact) == Stage::Success);
  }
  Nvs manual{Requested}, unknown, broken{-1, false}, corrupt{255};
  assert(decide(manual, exact) == Stage::Installing);  // force reinstall
  assert(decide(manual, exact) == Stage::Success);
  assert(decide(unknown, {}) == Stage::Unavailable && decide(unknown, old) != Stage::Installing);
  assert(decide(broken, old) == Stage::StorageError && decide(corrupt, old) == Stage::StorageError);
  std::ifstream in("assets/esp32c6-v3.0.7.bin", std::ios::binary);
  std::vector<uint8_t> image((std::istreambuf_iterator<char>(in)), {});
  assert(image.size() == imageSize);
  for (int fail = 0; fail <= 4; ++fail) {
    Mock m;
    m.failure = fail;
    unsigned progress = 0;
    auto err = transfer(m, image.data(), image.size(), [&](unsigned pct) {
      assert(pct > progress && pct <= 100);
      progress = pct;
    });
    if (fail)
      assert(err && !m.activated && progress < 100);
    else
      assert(!err && m.activated && progress == 100 && image == m.bytes);
  }
  image[12] = 0;
  Mock m;
  assert(transfer(m, image.data(), image.size(), [](unsigned) {}) && m.bytes.empty());
  std::cout << "C6 first boot, exact versions, manual reinstall, NVS, OTA and failures passed.\n";
}
