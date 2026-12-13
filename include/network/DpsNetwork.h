#pragma once
#include "ui/Language.h"
#include "hardware/WifiQr.h"
#include <mutex>
#include <cstdio>

namespace dps {
enum class WifiMode : uint8_t { Ap, Client, Both };
constexpr bool hasAp(WifiMode m) { return m != WifiMode::Client; }
constexpr bool hasClient(WifiMode m) { return m != WifiMode::Ap; }

struct WifiPlan {
  WifiMode mode = WifiMode::Ap;
  bool open = false, forget = false;
  wifiqr::Credentials scanned{};
  bool valid(bool saved) const {
    return mode <= WifiMode::Both && (!hasClient(mode) || (!forget && (saved || scanned.ssid[0])));
  }
};
struct SavedWifi {
  uint8_t version = 1;
  WifiMode mode = WifiMode::Ap;
  uint8_t open = 0;
  wifiqr::Credentials client{};
  bool valid() const {
    return version == 1 && mode <= WifiMode::Both && open <= 1 && (!hasClient(mode) || client.ssid[0]) &&
           std::memchr(client.ssid, 0, sizeof(client.ssid)) &&
           std::memchr(client.password, 0, sizeof(client.password));
  }
};
inline SavedWifi resolve(const SavedWifi& saved, const WifiPlan& plan) {
  SavedWifi next = saved;
  next.mode = plan.mode;
  next.open = hasAp(plan.mode) && plan.open;
  if (plan.forget)
    next.client = {};
  else if (hasClient(plan.mode) && plan.scanned.ssid[0])
    next.client = plan.scanned;
  return next;
}
// Only display data crosses from the radio task to the UI/HTTP tasks.
// No STA password is included in this snapshot.
struct NetworkInfo {
  WifiMode mode = WifiMode::Ap;
  bool ready = false, busy = true, open = false, server = false;
  char name[24]{}, password[16]{}, client[33]{}, apIp[16]{}, staIp[16]{}, code[10]{};
  const char* message = de::startingWifi;
  bool requireCode() const { return open || hasClient(mode); }
  bool acceptsHost(const char* host) const {
    for (auto ip : {apIp, staIp}) {
      auto n = std::strlen(ip);
      if (n && !std::strncmp(ip, host, n) && (!host[n] || !std::strcmp(host + n, ":80"))) return true;
    }
    return false;
  }
};
class Network {
  std::mutex lock;
  NetworkInfo info{};
  WifiPlan request{};
  bool queued = false;

 public:
  NetworkInfo snapshot() {
    std::lock_guard guard(lock);
    return info;
  }
  void publish(const NetworkInfo& value) {
    std::lock_guard guard(lock);
    if (!queued) info = value;
  }
  bool apply(const WifiPlan& plan) {
    std::lock_guard guard(lock);
    if (info.busy || !plan.valid(info.client[0])) return false;
    request = plan;
    queued = info.busy = true;
    info.message = de::switchingWifi;
    return true;
  }
  bool take(WifiPlan& plan) {
    std::lock_guard guard(lock);
    if (!queued) return false;
    plan = request;
    request = {};
    queued = false;
    return true;
  }
};
extern Network network;
bool startHttp();
void startWeb();
}  // namespace dps
