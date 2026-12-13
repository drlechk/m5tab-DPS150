#pragma once
#include <cstddef>
#include <cstdint>
namespace dps::camera {
// Use the same transaction lock as touch, M5Unified and codec control. The IDF
// master-driver lock alone does not serialize M5GFX's direct-register I2C.
template <class Bus>
bool transfer(Bus& bus, uint8_t address, uint32_t frequency, const uint8_t* tx, size_t txSize, uint8_t* rx,
              size_t rxSize) {
  if ((!txSize && !rxSize) || (txSize && !tx) || (rxSize && !rx)) return false;
  if (!bus.start(address, txSize == 0, frequency)) return false;
  bool ok = true;
  if (txSize) ok = bus.write(tx, txSize);
  if (ok && rxSize && txSize) ok = bus.restart(address, true, frequency);
  if (ok && rxSize) ok = bus.read(rx, rxSize, true);
  const bool stopped = bus.stop();
  return ok && stopped;
}
}  // namespace dps::camera
