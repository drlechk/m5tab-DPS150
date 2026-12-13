#include "App.h"
#include <Arduino.h>
#include "Diagnostics.h"
#include "control/SerialBridge.h"
#include <usb/usb_host.h>
#include <usb/usb_helpers.h>
#include <usb/cdc_acm_host.h>

namespace dps {
Controller device;
namespace {
std::atomic<bool> lost{false};
std::atomic<int> transferError{0};
QueueHandle_t detected;
bool powerEnabled;
std::mutex replyLock;
bool relayReplies = false;
std::atomic<bool> congested{false};

void routeReplies(bool active) {
  std::lock_guard guard(replyLock);
  relayReplies = active;
}

void report(UsbStatus& u, UsbStage stage, int error = 0) {
  u.stage = stage;
  u.error = error;
  u.power = powerEnabled;
  device.setUsb(u);
  dps::diagnostics.printf("[USB] %s P3=%u addr=%u %04X:%04X IF=%u err=%d\n", u.label(), u.power, u.address,
                          u.vid, u.pid, u.interface, error);
}
void logState() {
  static uint32_t last = 0;
  auto now = millis();
  if (now - last < 2500) return;
  last = now;
  const auto s = device.snapshot();
  dps::diagnostics.printf(
      "[USB] %s %04X:%04X IF=%u P3=%u err=%d | %s model=%.23s fw=%.23s RX=%lu frames=%lu checksum=%lu "
      "invalidFF=%lu samples=%lu %.1f Hz\n",
      s.usbLabel(), s.usb.vid, s.usb.pid, s.usb.interface, s.usb.power, s.usb.error, s.connection(), s.model,
      s.firmware, (unsigned long)s.received, (unsigned long)s.frames, (unsigned long)s.errors,
      (unsigned long)s.badDumps, (unsigned long)s.seq, s.hz);
}
void events(void*) {
  for (;;) {
    uint32_t flags = 0;
    usb_host_lib_handle_events(portMAX_DELAY, &flags);
    if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) usb_host_device_free_all();
  }
}
// Descriptors are only valid inside this callback. Hand a copy of the
// identifiers to the writer, never open or block the CDC task here.
void discovered(usb_device_handle_t dev) {
  const usb_device_desc_t* desc = nullptr;
  const usb_config_desc_t* config = nullptr;
  usb_device_info_t info{};
  if (usb_host_get_device_descriptor(dev, &desc) != ESP_OK || usb_host_device_info(dev, &info) != ESP_OK ||
      desc->bDeviceClass == USB_CLASS_HUB)
    return;
  UsbStatus u{};
  u.address = info.dev_addr;
  u.vid = desc->idVendor;
  u.pid = desc->idProduct;
  if (usb_host_get_active_config_descriptor(dev, &config) == ESP_OK) {
    auto* p = reinterpret_cast<const usb_standard_desc_t*>(config);
    int offset = 0;
    while ((p = usb_parse_next_descriptor_of_type(p, config->wTotalLength, USB_B_DESCRIPTOR_TYPE_INTERFACE,
                                                  &offset))) {
      if (p->bLength < sizeof(usb_intf_desc_t)) continue;
      auto* iface = reinterpret_cast<const usb_intf_desc_t*>(p);
      if (iface->bInterfaceClass == USB_CLASS_COMM && !iface->bAlternateSetting) {
        u.interface = iface->bInterfaceNumber;
        break;
      }
    }
  }
  xQueueOverwrite(detected, &u);
}
bool present(uint8_t address) {
  uint8_t list[10];
  int count = 0;
  if (usb_host_device_addr_list_fill(sizeof(list), list, &count) != ESP_OK) return false;
  return std::find(list, list + count, address) != list + count;
}
bool rx(const uint8_t* data, size_t n, void*) {
  {
    std::lock_guard guard(replyLock);
    // HWCDC is non-blocking. Stop on overflow instead of silently
    // continuing with truncated replies or repeating the PC's command.
    if (relayReplies && (Serial.availableForWrite() < int(n) || Serial.write(data, n) != n)) {
      relayReplies = false;
      congested = true;
    }
  }
  device.feed(data, n, millis());
  return true;
}
void event(const cdc_acm_host_dev_event_data_t* e, void*) {
  if (e->type == CDC_ACM_HOST_DEVICE_DISCONNECTED) lost = true;
  if (e->type == CDC_ACM_HOST_ERROR) {
    transferError = e->data.error;
    lost = true;
  }
}
esp_err_t send(cdc_acm_dev_hdl_t handle, const Packet& packet) {
  return cdc_acm_host_data_tx_blocking(handle, packet.bytes, packet.size, 300);
}
void relay(cdc_acm_dev_hdl_t handle) {
  diagnostics.mute(true);
  congested = false;
  HostFrames requests;
  // Discard any bytes sent before the user granted control.
  for (int n = Serial.available(); n > 0; --n) Serial.read();
  device.bridgeReady();
  uint32_t lastPlugged = millis();
  uint32_t lastPoll = lastPlugged;
  bool started = false;
  auto forward = [&](const uint8_t* frame, size_t n) {
    // Let the last tablet GET finish before exposing replies to the PC.
    const uint32_t age = millis() - lastPoll;
    if (!started && age < 50) delay(50 - age);
    if (lost || congested || device.snapshot().bridge != Bridge::Ready) return false;
    routeReplies(true);
    started = true;
    auto err = cdc_acm_host_data_tx_blocking(handle, frame, n, 300);
    if (err == ESP_OK) return true;
    transferError = err;
    lost = true;
    return false;
  };
  while (!lost && !congested && device.snapshot().bridge == Bridge::Ready) {
    // Update passive sample rate and freshness. next() cannot issue any
    // queries or writes while the bridge owns this session.
    device.next(millis());
    if (HWCDC::isPlugged())
      lastPlugged = millis();
    else if (started && millis() - lastPlugged > 500)
      break;
    for (int i = 0; i < 64; ++i) {
      int b = Serial.read();
      if (b < 0 || !requests.push(uint8_t(b), millis(), forward)) break;
    }
    // Keep measuring while waiting for the PC. After its first valid
    // request, only observe replies, even between very slow PC polls.
    if (!started && !lost && millis() - lastPoll >= 50) {
      lastPoll = millis();
      auto err = send(handle, read(All));
      if (err != ESP_OK) {
        transferError = err;
        lost = true;
      }
    }
    delay(1);
  }
  routeReplies(false);
  if (congested) transferError = ESP_ERR_NO_MEM;
}
esp_err_t install() {
  detected = xQueueCreate(1, sizeof(UsbStatus));
  if (!detected) return ESP_ERR_NO_MEM;
  usb_host_config_t config{};
  config.peripheral_map = 1;  // ESP32-P4 HS / UTMI, USB-A
  config.intr_flags = ESP_INTR_FLAG_LEVEL1;
  // Defer enumeration until the descriptor listener is registered, including
  // when the power supply was already plugged in at boot.
  config.root_port_unpowered = true;
  // With CONFIG_USB_HOST_ENABLE_ENUM_FILTER_CALLBACK enabled, IDF 5.5.5
  // cancels enumeration if this callback is null (enum.c, select_active_configuration).
  // Allow USB discovery for diagnostics. Only candidate() devices enter session().
  config.enum_filter_cb = [](const usb_device_desc_t*, uint8_t* configuration) {
    *configuration = 1;
    return true;
  };
  auto error = usb_host_install(&config);
  if (error != ESP_OK) return error;
  if (xTaskCreate(events, "usb-events", 4096, nullptr, 20, nullptr) != pdPASS) return ESP_ERR_NO_MEM;
  cdc_acm_host_driver_config_t driver{6144, 10, 0, discovered};
  error = cdc_acm_host_install(&driver);
  if (error != ESP_OK) return error;
  return usb_host_lib_set_root_port_power(true);
}
void session(UsbStatus& u) {
  cdc_acm_host_open_config_t cfg{};
  cfg.vid = u.vid;
  cfg.pid = u.pid;
  cfg.dev_addr = u.address;
  cfg.interface_idx = u.interface;
  cfg.connection_timeout_ms = 300;
  cfg.in_buffer_size = 0;  // one endpoint packet; parser joins split replies
  cfg.out_buffer_size = 260;
  cfg.event_cb = event;
  cfg.data_cb = rx;
  cdc_acm_dev_hdl_t handle = nullptr;
  lost = false;
  transferError = 0;
  report(u, UsbStage::Opening);
  auto error = cdc_acm_host_open(&cfg, &handle);
  if (error != ESP_OK) {
    report(u, UsbStage::OpenError, error);
    return;
  }
  cdc_acm_line_coding_t line{115200, 0, 0, 8};
  auto coding = cdc_acm_host_line_coding_set(handle, &line);
  auto control = cdc_acm_host_set_control_line_state(handle, true, true);
  dps::diagnostics.printf("[USB] 115200 8N1: %s RTS/DTR: %s\n", esp_err_to_name(coding),
                          esp_err_to_name(control));
  report(u, UsbStage::Connected, coding != ESP_OK ? coding : control);
  delay(150);
  if (!lost && !device.snapshot().paused) {
    device.connect(millis());
    while (!lost && !device.snapshot().paused && !device.expired(millis())) {
      if (device.snapshot().bridge == Bridge::Starting) {
        relay(handle);
        diagnostics.mute(false);
        break;
      }
      auto packet = device.next(millis());
      if (packet.size && (error = send(handle, packet)) != ESP_OK) {
        transferError = error;
        lost = true;
        break;
      }
      logState();
      delay(2);
    }
    device.disconnect(lost ? de::unplugged : de::noReply);
    if (!lost) {
      delay(55);
      send(handle, encode(0xc1, 0, 0));
      delay(100);
    }
  }
  // Close on the writer task, never concurrently with a blocking write.
  cdc_acm_host_close(handle);
  if (transferError) report(u, UsbStage::TransferError, transferError);
}
void run(void*) {
  UsbStatus u;
  const auto error = install();
  if (error != ESP_OK) {
    report(u, UsbStage::HostError, error);
    for (;;) {
      logState();
      delay(1000);
    }
  }
  report(u, UsbStage::Waiting);
  for (;;) {
    logState();
    UsbStatus found;
    if (xQueueReceive(detected, &found, pdMS_TO_TICKS(100)) == pdTRUE) {
      u = found;
      report(u, u.candidate() ? UsbStage::Opening : UsbStage::Other);
    }
    if (!u.address) continue;
    if (!present(u.address)) {
      u = {};
      report(u, UsbStage::Waiting);
      continue;
    }
    if (!u.candidate() || device.snapshot().paused) continue;
    session(u);
    delay(250);
  }
}
}  // namespace
void startUsb(bool power) {
  powerEnabled = power;
  if (xTaskCreatePinnedToCore(run, "dps-usb", 7168, nullptr, 7, nullptr, 0) != pdPASS) {
    UsbStatus u;
    report(u, UsbStage::HostError, ESP_ERR_NO_MEM);
  }
}
}  // namespace dps
