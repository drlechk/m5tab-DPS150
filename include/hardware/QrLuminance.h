#pragma once
#include <cstdint>
#include <cstddef>
namespace dps::wifiqr {
// The preview and decoder use the same central 720x720 pixels of the
// 1280x720 sensor. Crop, never stretch a widescreen frame into a square.
constexpr unsigned sensorWidth = 1280, sensorHeight = 720;
constexpr unsigned cropSize = sensorHeight, cropLeft = (sensorWidth - cropSize) / 2;
constexpr unsigned decodeWidth = cropSize / 2, decodeHeight = cropSize / 2;
inline const uint8_t* squareCrop(const uint8_t* frame) { return frame + cropLeft * 2; }
// Rotate the scaled preview 90 degrees clockwise for the portrait display.
// The decoder keeps sensor orientation; quirc handles all four rotations.
inline void squarePreview(const uint8_t* crop, size_t stride, uint16_t* output, unsigned size) {
  for (unsigned y = 0; y < size; ++y) {
    const auto* row = reinterpret_cast<const uint16_t*>(crop + (y * cropSize / size) * stride);
    for (unsigned x = 0; x < size; ++x) output[x * size + (size - 1 - y)] = row[x * cropSize / size];
  }
}
// RGB565 from the P4 ISP -> area-averaged quirc luminance. stride is in bytes.
inline void luminance2x(const uint8_t* source, size_t stride, uint8_t* gray, unsigned width,
                        unsigned height) {
  for (unsigned y = 0; y < height; ++y) {
    const auto* row = reinterpret_cast<const uint16_t*>(source + y * 2 * stride);
    const auto* next = reinterpret_cast<const uint16_t*>(source + (y * 2 + 1) * stride);
    for (unsigned x = 0; x < width; ++x) {
      unsigned sum = 0;
      const uint16_t colors[] = {row[2 * x], row[2 * x + 1], next[2 * x], next[2 * x + 1]};
      for (uint16_t c : colors)
        sum +=
            (((c >> 11) * 255 / 31) * 77 + (((c >> 5) & 63) * 255 / 63) * 150 + ((c & 31) * 255 / 31) * 29) >>
            8;
      gray[y * width + x] = sum / 4;
    }
  }
}
}  // namespace dps::wifiqr
