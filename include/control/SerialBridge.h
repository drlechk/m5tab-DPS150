#pragma once
#include "control/Protocol.h"

namespace dps {
// Assemble host requests before touching USB-A. Both zero-length GETs and
// GETs with one dummy byte are used in the wild. Keep all payload bytes.
class HostFrames {
  uint8_t bytes[260]{};
  size_t used = 0;
  uint32_t last = 0;

 public:
  template <class Send>
  bool push(uint8_t b, uint32_t now, Send send) {
    if (now - last > 250) used = 0;
    last = now;
    if (!used && b != 0xf1) return true;
    bytes[used++] = b;
    if (used < 5 || used < 5u + bytes[3]) return true;
    const auto size = used;
    used = 0;
    // Never reinterpret bytes embedded in a damaged write as new commands.
    if (bytes[size - 1] != checksum(bytes + 2, size - 3)) return true;
    return send(bytes, size);
  }
};
}  // namespace dps
