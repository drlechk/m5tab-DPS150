#include "network/DpsNetwork.h"
#include "network/C6Firmware.h"
#include "control/Controller.h"
#include <Arduino.h>
#include "Diagnostics.h"
#include <WiFi.h>
#include <Preferences.h>
#include <esp32-hal-hosted.h>
#include <esp_random.h>

namespace dps {
Network network;
namespace {
// Adapted from FilterLab's WifiController. This task alone owns WiFi.mode,
// STA association and softAP. Neither LVGL nor the USB writer waits for DHCP.
class Radio {
  Preferences prefs;
  NetworkInfo info{};
  SavedWifi saved{}, active{};
  bool storage = false, started = false, trial = false, rollback = false;
  bool associationStarted = false;
  uint32_t lastReport = 0;
  uint32_t attempt = 0, retryAt = 0;
  bool connected() const {
    return associationStarted && hasClient(active.mode) && WiFi.status() == WL_CONNECTED &&
           WiFi.localIP() != IPAddress(0, 0, 0, 0) && WiFi.SSID() == active.client.ssid;
  }
  void refresh() {
    info.staIp[0] = 0;
    if (connected()) {
      WiFi.localIP().toString().toCharArray(info.staIp, sizeof(info.staIp));
      // Common home routers also use 192.168.4.x. Move the local AP if needed.
      if (info.apIp[0] && WiFi.localIP()[0] == 192 && WiFi.localIP()[1] == 168 && WiFi.localIP()[2] == 4 &&
          WiFi.softAPIP()[2] == 4) {
        const IPAddress alt(192, 168, 54, 1);
        WiFi.softAPConfig(alt, alt, IPAddress(255, 255, 255, 0));
      }
    }
    if (info.apIp[0]) WiFi.softAPIP().toString().toCharArray(info.apIp, sizeof(info.apIp));
    info.ready = info.server && (info.apIp[0] || info.staIp[0]);
    if (!lastReport || millis() - lastReport >= 10000) {
      auto fw = c6::monitor.snapshot();
      dps::diagnostics.printf("[C6] installed=%lu.%lu.%lu target=%s stage=%u\n",
                              (unsigned long)fw.version.major, (unsigned long)fw.version.minor,
                              (unsigned long)fw.version.patch, c6::target, unsigned(fw.stage));
      dps::diagnostics.printf("[WLAN] mode=%s AP=%d STA=%d HTTP=%d pending=%d\n",
                              active.mode == WifiMode::Both ? "AP+STA"
                              : hasAp(active.mode)          ? "AP"
                                                            : "STA",
                              !!info.apIp[0], !!info.staIp[0], info.server, info.busy);
      lastReport = millis();
    }
    network.publish(info);
  }
  void join() {
    WiFi.setAutoReconnect(false);
    // Even a replacement with the same SSID must obtain a fresh association
    // before the new password is allowed into NVS.
    associationStarted = false;
    retryAt = millis() + 25000;
    if (!WiFi.STA.begin(false)) return;
    if (!WiFi.disconnect(false, false, 1000) && WiFi.STA.connected()) return;
    WiFi.setAutoReconnect(true);
    associationStarted =
        WiFi.STA.connect(active.client.ssid, active.client.password[0] ? active.client.password : nullptr);
  }
  bool configure(const SavedWifi& next) {
    const bool station = hasClient(next.mode);
    const bool keep = started && station && connected() && !strcmp(active.client.ssid, next.client.ssid) &&
                      !strcmp(active.client.password, next.client.password);
    active = next;
    associationStarted = keep;
    lastReport = 0;
    info.mode = active.mode;
    info.open = active.open;
    info.busy = true;
    info.ready = false;
    info.apIp[0] = info.staIp[0] = 0;
    strcpy(info.client, active.client.ssid);
    info.message = de::switchingWifi;
    network.publish(info);
    if (!station) WiFi.setAutoReconnect(false);
    const auto mode = active.mode == WifiMode::Both ? WIFI_AP_STA : station ? WIFI_STA : WIFI_AP;
    started = WiFi.mode(mode);
    if (!started) return false;
    WiFi.setSleep(false);
    if (hasAp(active.mode)) {
      if (!WiFi.softAP(info.name, active.open ? nullptr : info.password, 1, 0, 4)) return false;
      WiFi.softAPIP().toString().toCharArray(info.apIp, sizeof(info.apIp));
    }
    if (!info.server) info.server = startHttp();
    if (station && !keep) join();
    attempt = millis();
    info.message = station ? de::connecting : de::accessPoint;
    return true;
  }
  void commit() {
    if (trial) {
      saved = active;
      if (!storage || prefs.putBytes("settings", &saved, sizeof(saved)) != sizeof(saved))
        info.message = de::saveFailed;
    }
    trial = info.busy = false;
  }
  void restore() {
    trial = false;
    rollback = true;
    if (!configure(saved)) {
      SavedWifi fallback;
      fallback.client = saved.client;
      configure(fallback);
    }
    info.busy = false;
    info.message = de::connectionFailed;
  }

 public:
  void run() {
    hostedSetPins(12, 13, 11, 10, 9, 8, 15);
    WiFi.persistent(false);
    // Like FilterLab, start the SDIO transport without associating to a router.
    if (WiFi.mode(WIFI_STA)) WiFi.STA.begin(false);
    c6::boot();
    device.maintenance(false);
    snprintf(info.name, sizeof(info.name), "DPS-150-%04X", unsigned(ESP.getEfuseMac() >> 32) & 65535);
    constexpr char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    for (int j = 0; j < 12; ++j) info.password[j] = alphabet[esp_random() % 32];
    snprintf(info.code, sizeof(info.code), "%08lu", (unsigned long)(esp_random() % 100000000));
    storage = prefs.begin("dps-wifi", false);
    if (storage && prefs.isKey("settings") && prefs.getBytesLength("settings") == sizeof(saved)) {
      SavedWifi stored;
      if (prefs.getBytes("settings", &stored, sizeof(stored)) == sizeof(stored) && stored.valid())
        saved = stored;
    }
    if (!configure(saved)) restore();
    info.busy = false;
    for (;;) {
      WifiPlan plan;
      if (network.take(plan)) {
        rollback = false;
        trial = true;
        const auto next = resolve(saved, plan);
        if (!configure(next))
          restore();
        else if (!hasClient(active.mode) || connected()) {
          info.message = hasClient(active.mode) ? de::wifiConnected : de::accessPoint;
          commit();
        }
      }
      if (hasClient(active.mode)) {
        if (connected()) {
          if (info.busy || (!info.staIp[0] && !rollback)) info.message = de::wifiConnected;
          if (trial) commit();
        } else if (trial && millis() - attempt >= 18000) {
          restore();
        } else if (!trial && int32_t(millis() - retryAt) >= 0) {
          if (!rollback) info.message = de::retry;
          join();
        } else if (info.staIp[0] && !rollback)
          info.message = de::wifiDisconnected;
      }
      if (!info.server) info.message = de::noServer;
      refresh();
      delay(300);
    }
  }
};
}  // namespace
void startWeb() {
  device.maintenance(true);
  if (xTaskCreate(
          [](void*) {
            Radio radio;
            radio.run();
          },
          "dps-wifi", 8192, nullptr, 3, nullptr) != pdPASS) {
    device.maintenance(false);
    c6::monitor.set({{}, c6::Stage::Unavailable});
    NetworkInfo info;
    info.message = de::wifiFailed;
    network.publish(info);
  }
}
}  // namespace dps
