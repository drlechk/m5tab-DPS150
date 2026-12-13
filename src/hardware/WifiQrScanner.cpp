// Tab5 camera bring-up follows M5Stack/M5Tab5-UserDemo (MIT),
// platforms/tab5/main/hal/components/hal_camera.cpp. See docs/wifi-qr.md.
#include "hardware/WifiQrScanner.h"
#include "hardware/QrLuminance.h"
#include <Arduino.h>
#include "Diagnostics.h"
#include <M5Unified.h>
#include <atomic>
#include <mutex>
#include <memory>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <esp_heap_caps.h>
#include <driver/i2c_master.h>
#include <esp_video_init.h>
#include <esp_video_device.h>
#include <esp_video_ioctl.h>
#include <esp_ipa.h>
#include <esp_video_isp_pipeline.h>
#include <linux/videodev2.h>
#include <quirc.h>

#if !CONFIG_CAM_CTLR_MIPI_CSI_ISR_CACHE_SAFE
#error "Tab5 CSI requires cache-safe ISR context in internal RAM (configure_camera.py)"
#endif

namespace dps::wifiqr {
namespace {
std::mutex mutex;
std::atomic<bool> cancelled{false};
bool running = false, hasResult = false;
State current = State::Idle;
Diagnostic lastError;
Credentials result;
uint16_t* preview = nullptr;
uint32_t previewRevision = 0;
constexpr uint32_t flags = ESP_VIDEO_INIT_FLAGS_MIPI_CSI | ESP_VIDEO_INIT_FLAGS_ISP;
bool failed(const char* stage, int code = errno) {
  {
    std::lock_guard<std::mutex> lock(mutex);
    lastError = {stage, code};
  }
  dps::diagnostics.printf("[WIFI-QR] camera failed at %s (code=%d)\n", stage, code);
  return false;
}
void status(State value) {
  std::lock_guard<std::mutex> lock(mutex);
  if (!cancelled.load()) current = value;
}
// P6 on expander 0 is the sensor reset line. The USB host uses expander 1.
bool cameraReset(bool held) {
  auto& io = M5.getIOExpander(0);
  return io.digitalWrite(6, !held) && io.setDirection(6, true) && io.setHighImpedance(6, false) &&
         io.setPullMode(6, m5::IOExpander_Base::pull_none);
}
class Camera {
 public:
  int fd = -1;
  uint32_t width = 0, height = 0, stride = 0;
  uint8_t* buffers[2]{};
  size_t lengths[2]{};
  bool video = false, streaming = false, clock = false;
  ~Camera() {
    const int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (streaming) ioctl(fd, VIDIOC_STREAMOFF, &type);
    for (unsigned i = 0; i < 2; ++i)
      if (buffers[i]) munmap(buffers[i], lengths[i]);
    if (fd >= 0) close(fd);
    if (video) esp_video_deinit_with_flags(flags);
    cameraReset(true);
    if (clock) ledcDetach(36);
  }
  bool begin() {
    const auto* tuning = esp_ipa_pipeline_get_config("SC202CS");
    if (!tuning || !tuning->agc || !tuning->awb || !tuning->aen)
      return failed("SC202CS image tuning missing", ESP_ERR_NOT_FOUND);
    // M5GFX owns the already initialized internal bus. Never create/delete a
    // second driver on these pins: touch, audio and power management share it.
    i2c_master_bus_handle_t bus = nullptr;
    if (i2c_master_get_bus_handle(M5.In_I2C.getPort(), &bus) != ESP_OK || !bus)
      return failed("shared I2C bus");
    if (!cameraReset(true)) return failed("sensor reset");
    // Dedicated channel; Arduino allocates a separate timer. setup()
    // selects PLL/80 MHz before the backlight claims the shared source clock.
    clock = ledcAttachChannel(36, 24000000, 1, 6);
    if (!clock || !ledcWriteChannel(6, 1)) return failed("24 MHz XCLK");
    dps::diagnostics.printf("[WIFI-QR] XCLK=%lu Hz\n", static_cast<unsigned long>(ledcReadFreq(36)));
    vTaskDelay(pdMS_TO_TICKS(5));
    if (!cameraReset(false)) return failed("sensor reset release");
    vTaskDelay(pdMS_TO_TICKS(20));
    esp_video_init_csi_config_t csi{};
    csi.sccb_config.init_sccb = false;
    csi.sccb_config.i2c_handle = bus;
    csi.sccb_config.freq = 400000;
    csi.reset_pin = csi.pwdn_pin = GPIO_NUM_NC;
    esp_video_init_config_t config{};
    config.csi = &csi;
    const auto error = esp_video_init_with_flags(&config, flags);
    if (error != ESP_OK) {
      return failed("sensor / CSI / ISP init", error);
    }
    video = true;
    esp_video_isp_pipeline_agc_status_t agc = ESP_VIDEO_ISP_PIPELINE_AGC_DISABLE;
    const auto tuningError = esp_video_isp_pipeline_get_agc_status(&agc);
    if (tuningError != ESP_OK || agc != ESP_VIDEO_ISP_PIPELINE_AGC_ENABLE)
      return failed("automatic exposure not active",
                    tuningError != ESP_OK ? tuningError : ESP_ERR_INVALID_STATE);
    dps::diagnostics.println("[WIFI-QR] SC202CS image tuning loaded; automatic exposure active");
    fd = open(ESP_VIDEO_MIPI_CSI_DEVICE_NAME, O_RDONLY);
    if (fd < 0) return failed("open CSI device");
    v4l2_format format{};
    format.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (ioctl(fd, VIDIOC_G_FMT, &format)) return failed("get sensor format");
    format.fmt.pix.pixelformat = V4L2_PIX_FMT_RGB565;
    if (ioctl(fd, VIDIOC_S_FMT, &format) || ioctl(fd, VIDIOC_G_FMT, &format)) return failed("RGB565 format");
    width = format.fmt.pix.width;
    height = format.fmt.pix.height;
    stride = format.fmt.pix.bytesperline ? format.fmt.pix.bytesperline : width * 2;
    if (format.fmt.pix.pixelformat != V4L2_PIX_FMT_RGB565 || width != 1280 || height != 720 ||
        stride < width * 2)
      return failed("frame dimensions/stride");
    // A missing/disconnected camera must not trap cancellation in DQBUF.
    timeval timeout{0, 250000};
    if (ioctl(fd, VIDIOC_S_DQBUF_TIMEOUT, &timeout)) return failed("capture timeout setup");
    v4l2_requestbuffers request{};
    request.count = 2;
    request.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    request.memory = V4L2_MEMORY_MMAP;
    if (ioctl(fd, VIDIOC_REQBUFS, &request) || request.count != 2) return failed("allocate camera buffers");
    for (unsigned i = 0; i < 2; ++i) {
      v4l2_buffer buffer{};
      buffer.index = i;
      buffer.type = request.type;
      buffer.memory = request.memory;
      if (ioctl(fd, VIDIOC_QUERYBUF, &buffer) || buffer.length < stride * height)
        return failed("query camera buffer");
      auto* address = mmap(nullptr, buffer.length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, buffer.m.offset);
      if (!address || address == MAP_FAILED) return failed("map camera buffer");
      buffers[i] = static_cast<uint8_t*>(address);
      lengths[i] = buffer.length;
      if (ioctl(fd, VIDIOC_QBUF, &buffer)) return failed("queue camera buffer");
    }
    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    streaming = ioctl(fd, VIDIOC_STREAMON, &type) == 0;
    return streaming || failed("start CSI stream");
  }
};
void capture() {
  Camera camera;
  if (cancelled.load()) return;
  if (!camera.begin()) {
    status(State::CameraError);
    return;
  }
  std::unique_ptr<quirc, decltype(&quirc_destroy)> decoder(quirc_new(), quirc_destroy);
  // quirc_decode has a ~9 KB internal work area; keep its input/output off stack.
  std::unique_ptr<quirc_code> code(new (std::nothrow) quirc_code);
  std::unique_ptr<quirc_data> data(new (std::nothrow) quirc_data);
  if (!decoder || !code || !data || quirc_resize(decoder.get(), decodeWidth, decodeHeight)) {
    failed("allocate QR decoder");
    status(State::CameraError);
    return;
  }
  {
    std::lock_guard<std::mutex> lock(mutex);
    preview = static_cast<uint16_t*>(
        heap_caps_calloc(previewWidth * previewHeight, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  }
  if (!preview) {
    failed("allocate preview");
    status(State::CameraError);
    return;
  }
  status(State::Scanning);
  const uint32_t started = millis();
  uint32_t lastFrame = started, messageAt = 0;
  bool firstFrame = true;
  while (!cancelled.load() && millis() - started < 90000) {
    v4l2_buffer frame{};
    frame.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    frame.memory = V4L2_MEMORY_MMAP;
    if (ioctl(camera.fd, VIDIOC_DQBUF, &frame)) {
      if (millis() - lastFrame > 3000) {
        failed("receive frame timeout");
        status(State::CameraError);
        return;
      }
      vTaskDelay(1);
      continue;
    }
    if (frame.index >= 2) {
      failed("frame index");
      status(State::CameraError);
      return;
    }
    // The sensor can deliver an incomplete frame while starting. Requeue it
    // without displaying/decoding it; still fail after 3 s without a good frame.
    if ((frame.flags & V4L2_BUF_FLAG_ERROR) || frame.bytesused < camera.stride * camera.height) {
      if (ioctl(camera.fd, VIDIOC_QBUF, &frame) || millis() - lastFrame > 3000) {
        failed("incomplete frames");
        status(State::CameraError);
        return;
      }
      vTaskDelay(1);
      continue;
    }
    lastFrame = millis();
    if (firstFrame) {
      dps::diagnostics.printf(
          "[WIFI-QR] first frame: %lux%lu, %lu bytes\n", static_cast<unsigned long>(camera.width),
          static_cast<unsigned long>(camera.height), static_cast<unsigned long>(frame.bytesused));
      firstFrame = false;
    }
    auto* gray = quirc_begin(decoder.get(), nullptr, nullptr);
    const auto* pixels = squareCrop(camera.buffers[frame.index]);
    // Same central square as the preview, averaged 2x2 to 360x360. No mirror;
    // quirc_flip retries mirrored QR symbols after ECC failure.
    luminance2x(pixels, camera.stride, gray, decodeWidth, decodeHeight);
    {
      std::lock_guard<std::mutex> lock(mutex);
      static_assert(previewWidth == previewHeight);
      squarePreview(pixels, camera.stride, preview, previewWidth);
      ++previewRevision;
    }
    if (ioctl(camera.fd, VIDIOC_QBUF, &frame)) {
      failed("requeue frame");
      status(State::CameraError);
      return;
    }
    quirc_end(decoder.get());
    for (int i = 0; i < quirc_count(decoder.get()) && !cancelled.load(); ++i) {
      quirc_extract(decoder.get(), i, code.get());
      auto error = quirc_decode(code.get(), data.get());
      if (error == QUIRC_ERROR_DATA_ECC) {
        quirc_flip(code.get());
        error = quirc_decode(code.get(), data.get());
      }
      if (error != QUIRC_SUCCESS) continue;
      Credentials credentials;
      const auto parsed = parse(data->payload, data->payload_len, credentials);
      std::memset(data->payload, 0, sizeof(data->payload));
      if (parsed == ParseResult::Valid) {
        std::lock_guard<std::mutex> lock(mutex);
        if (!cancelled.load()) {
          result = credentials;
          hasResult = true;
          current = State::Found;
        }
        std::memset(&credentials, 0, sizeof(credentials));
        return;
      }
      status(parsed == ParseResult::NotWifi       ? State::NotWifi
             : parsed == ParseResult::Unsupported ? State::Unsupported
                                                  : State::Invalid);
      messageAt = millis();
    }
    if (messageAt && millis() - messageAt > 3000) {
      status(State::Scanning);
      messageAt = 0;
    }
    vTaskDelay(pdMS_TO_TICKS(60));
  }
  if (!cancelled.load()) status(State::TimedOut);
}
void worker(void*) {
  capture();  // all camera/decoder resources destroyed before publishing completion
  {
    std::lock_guard<std::mutex> lock(mutex);
    heap_caps_free(preview);
    preview = nullptr;
    running = false;
    if (cancelled.load()) {
      current = State::Idle;
      result = {};
      hasResult = false;
    }
  }
  vTaskDelete(nullptr);
}
}  // namespace
bool start() {
  std::lock_guard<std::mutex> lock(mutex);
  if (running) return false;
  result = {};
  hasResult = false;
  previewRevision = 0;
  lastError = {};
  cancelled.store(false);
  current = State::Starting;
  running = true;
  if (xTaskCreatePinnedToCore(worker, "wifi-qr", 24576, nullptr, 1, nullptr, 0) != pdPASS) {
    lastError = {"scanner task memory", ESP_ERR_NO_MEM};
    running = false;
    current = State::CameraError;
    return false;
  }
  return true;
}
void stop() {
  std::lock_guard<std::mutex> lock(mutex);
  cancelled.store(true);
  result = {};
  hasResult = false;
  current = running ? State::Stopping : State::Idle;
}
State state() {
  std::lock_guard<std::mutex> lock(mutex);
  return current;
}
Diagnostic diagnostic() {
  std::lock_guard<std::mutex> lock(mutex);
  return lastError;
}
bool takeResult(Credentials& out) {
  std::lock_guard<std::mutex> lock(mutex);
  if (!hasResult || running || cancelled.load()) return false;
  out = result;
  result = {};
  hasResult = false;
  return true;
}
bool copyPreview(uint16_t* destination, size_t pixels, uint32_t& revision) {
  std::lock_guard<std::mutex> lock(mutex);
  if (!destination || pixels < previewWidth * previewHeight || !preview || previewRevision == revision)
    return false;
  std::memcpy(destination, preview, previewWidth * previewHeight * 2);
  revision = previewRevision;
  return true;
}
}  // namespace dps::wifiqr
