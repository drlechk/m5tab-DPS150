#include "hardware/WifiQr.h"
#include "hardware/QrLuminance.h"
#include "hardware/WifiQrScanner.h"
#include "hardware/CameraSccbTransfer.h"
#include <quirc.h>
#include <lgfx_qrcode.h>
#include <cassert>
#include <vector>
#include <string>
#include <memory>
#include <iostream>
#include <random>
using namespace dps;
wifiqr::ParseResult parse(const std::string& s, wifiqr::Credentials& c) {
  return wifiqr::parse(reinterpret_cast<const uint8_t*>(s.data()), s.size(), c);
}
int main() {
  struct Bus {
    int failAt = 0, calls = 0, stops = 0;
    bool start(uint8_t address, bool read, uint32_t freq) {
      assert(address == 0x36 && !read && freq == 400000);
      return ++calls != failAt;
    }
    bool write(const uint8_t* p, size_t n) {
      assert(n == 2 && p[0] == 0x31 && p[1] == 7);
      return ++calls != failAt;
    }
    bool restart(uint8_t address, bool read, uint32_t freq) {
      assert(address == 0x36 && read && freq == 400000);
      return ++calls != failAt;
    }
    bool read(uint8_t* p, size_t n, bool nack) {
      assert(n == 1 && nack);
      *p = 0x23;
      return ++calls != failAt;
    }
    bool stop() {
      ++stops;
      return ++calls != failAt;
    }
  };
  for (int failed = 0; failed <= 5; ++failed) {
    Bus bus;
    bus.failAt = failed;
    const uint8_t reg[]{0x31, 7};
    uint8_t value = 0;
    assert(camera::transfer(bus, 0x36, 400000, reg, 2, &value, 1) == (failed == 0));
    assert(bus.stops == (failed == 1 ? 0 : 1));
    if (!failed) assert(value == 0x23);
  }
  using wifiqr::ParseResult;
  wifiqr::Credentials c;
  assert(parse(R"(WIFI:T:WPA;S:Lab\;Room\:2;P:pa\\ss\;word;H:true;;)", c) == ParseResult::Valid);
  assert(std::string(c.ssid) == "Lab;Room:2" && std::string(c.password) == "pa\\ss;word" && c.hidden);
  assert(parse("WIFI:S:Open network;T:nopass;;", c) == ParseResult::Valid && !c.password[0]);
  assert(parse("WIFI:S:Open network;;", c) == ParseResult::Valid);
  assert(parse("WIFI:S:WLAN;T:WPA3;P:abcdefgh;;", c) == ParseResult::Valid);
  assert(parse("WIFI:S:WLAN;T:SAE;P:abcdefgh;;", c) == ParseResult::Valid);
  assert(parse("WIFI:S:" + std::string(32, 's') + ";T:WPA;P:" + std::string(64, 'f') + ";;", c) ==
         ParseResult::Valid);
  for (const auto& invalid :
       {"WIFI:T:WPA;P:abcdefgh;;", "WIFI:S:x;S:y;;", "WIFI:S:x;T:WPA;P:short;;",
        "WIFI:S:x;T:nopass;P:password;;", "WIFI:S:x;P:abc\\", "WIFI:S:x", "WIFI:S:x;P:a;P:b;;"}) {
    const auto previous = c;
    assert(parse(invalid, c) == ParseResult::Invalid);
    assert(!std::memcmp(&previous, &c, sizeof(c)));
  }
  assert(parse("WIFI:S:" + std::string(33, 's') + ";;", c) == ParseResult::Invalid);
  assert(parse("WIFI:S:x;T:WPA;P:" + std::string(64, 'z') + ";;", c) == ParseResult::Invalid);
  assert(parse(std::string("WIFI:S:a\0b;;", 12), c) == ParseResult::Invalid);
  for (auto unsupported : {"WIFI:S:x;T:WEP;P:abcdefgh;;", "WIFI:S:x;T:WPA2-EAP;I:student;P:abcdefgh;;",
                           "WIFI:S:x;T:WPA;P:abcdefgh;E:PEAP;;"})
    assert(parse(unsupported, c) == ParseResult::Unsupported);
  assert(parse("https://example.org", c) == ParseResult::NotWifi);
  std::mt19937 rng(42);
  for (unsigned i = 0; i < 10000; ++i) {
    std::string random = "WIFI:";
    for (unsigned n = rng() % 1200; n; --n) random += char(rng());
    parse(random, c);
  }
  const char* payload = R"(WIFI:T:WPA;S:Lab\;Demo;P:strong-password;;)";
  QRCode qr;
  std::vector<uint8_t> modules(lgfx_qrcode_getBufferSize(5));
  assert(lgfx_qrcode_initText(&qr, modules.data(), 5, ECC_MEDIUM, payload) == 0);
  std::unique_ptr<quirc, decltype(&quirc_destroy)> decoder(quirc_new(), quirc_destroy);
  assert(decoder && !quirc_resize(decoder.get(), wifiqr::decodeWidth, wifiqr::decodeHeight));
  // Actual firmware RGB565 conversion, padded stride, rotation, mirror and
  // reduced contrast. Generate fixtures locally without passwords/services.
  constexpr unsigned stride = 1296;
  std::vector<uint16_t> camera(stride * 720);
  std::vector<uint16_t> preview(wifiqr::previewWidth * wifiqr::previewHeight);
  static_assert(wifiqr::previewWidth == wifiqr::previewHeight && wifiqr::previewWidth > 560);
  // Check crop boundaries with coordinate-marked rows and padding. No pixels
  // from the hidden sides or stride padding may appear in the square preview.
  for (unsigned y = 0; y < 720; ++y)
    for (unsigned x = 0; x < stride; ++x) camera[y * stride + x] = uint16_t(y * 17 + x);
  wifiqr::squarePreview(wifiqr::squareCrop(reinterpret_cast<const uint8_t*>(camera.data())), stride * 2,
                        preview.data(), wifiqr::previewWidth);
  for (unsigned y = 0; y < wifiqr::previewHeight; ++y)
    for (unsigned x = 0; x < wifiqr::previewWidth; ++x)
      assert(preview[y * wifiqr::previewWidth + x] ==
             camera[((wifiqr::previewWidth - 1 - x) * 720 / wifiqr::previewWidth) * stride + 280 +
                    y * 720 / wifiqr::previewHeight]);
  for (unsigned turn = 0; turn < 4; ++turn)
    for (bool mirror : {false, true}) {
      std::fill(camera.begin(), camera.end(), uint16_t(0xD6BA));
      for (int y = 0; y < qr.size; ++y)
        for (int x = 0; x < qr.size; ++x) {
          int sx = mirror ? qr.size - 1 - x : x, sy = y;
          for (unsigned r = 0; r < turn; ++r) {
            const int old = sx;
            sx = qr.size - 1 - sy;
            sy = old;
          }
          if (!lgfx_qrcode_getModule(&qr, sx, sy)) continue;
          for (int dy = 0; dy < 12; ++dy)
            for (int dx = 0; dx < 12; ++dx) camera[(128 + y * 12 + dy) * stride + 400 + x * 12 + dx] = 0x2104;
        }
      auto* gray = quirc_begin(decoder.get(), nullptr, nullptr);
      wifiqr::luminance2x(wifiqr::squareCrop(reinterpret_cast<const uint8_t*>(camera.data())), stride * 2,
                          gray, wifiqr::decodeWidth, wifiqr::decodeHeight);
      quirc_end(decoder.get());
      assert(quirc_count(decoder.get()) == 1);
      quirc_code code;
      quirc_data data;
      quirc_extract(decoder.get(), 0, &code);
      auto error = quirc_decode(&code, &data);
      if (error == QUIRC_ERROR_DATA_ECC) {
        quirc_flip(&code);
        error = quirc_decode(&code, &data);
      }
      assert(error == QUIRC_SUCCESS && !std::strcmp(reinterpret_cast<char*>(data.payload), payload));
      assert(wifiqr::parse(data.payload, data.payload_len, c) == ParseResult::Valid);
      assert(std::string(c.ssid) == "Lab;Demo");
    }
  std::cout << "Wi-Fi QR parser and camera-frame decoding passed\n";
}
