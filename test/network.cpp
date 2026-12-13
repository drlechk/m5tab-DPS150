#include "network/DpsNetwork.h"
#include <cassert>
#include <cstring>
#include <iostream>

using namespace dps;
int main() {
  Network network;
  NetworkInfo info{};
  assert(!info.ready && info.busy && !info.requireCode());
  info.busy = false;
  strcpy(info.apIp, "192.168.4.1");
  assert(info.acceptsHost("192.168.4.1:80") && !info.acceptsHost("192.168.4.10"));
  assert(!info.acceptsHost("192.168.4.1.bad") && !info.acceptsHost("192.168.4.1:8000"));
  network.publish(info);
  SavedWifi saved;
  WifiPlan plan;
  assert(saved.valid() && plan.valid(false));
  plan.mode = WifiMode::Client;
  assert(!network.apply(plan));
  strcpy(plan.scanned.ssid, "Test");
  strcpy(plan.scanned.password, "test-only");
  assert(network.apply(plan));
  network.publish(info);
  assert(network.snapshot().busy && !network.apply(plan));
  WifiPlan req;
  assert(network.take(req) && !network.take(req));
  auto next = resolve(saved, req);
  assert(next.valid() && !saved.client.ssid[0] && !strcmp(next.client.ssid, "Test"));
  saved = next;
  info.mode = WifiMode::Client;
  strcpy(info.staIp, "10.1.2.3");
  info.apIp[0] = 0;
  assert(info.requireCode() && info.acceptsHost("10.1.2.3") && !info.acceptsHost("192.168.4.1"));
  info.mode = WifiMode::Both;
  strcpy(info.apIp, "192.168.54.1");
  assert(info.requireCode() && info.acceptsHost("192.168.54.1") && info.acceptsHost("10.1.2.3:80"));
  plan = {};
  plan.mode = WifiMode::Both;
  plan.open = true;
  next = resolve(saved, plan);
  assert(next.open && !strcmp(next.client.password, "test-only"));
  plan.mode = WifiMode::Client;
  assert(!resolve(saved, plan).open && plan.valid(true));
  plan.forget = true;
  assert(!plan.valid(true));
  plan.mode = WifiMode::Ap;
  assert(!resolve(saved, plan).client.password[0]);
  info.mode = WifiMode::Ap;
  info.open = true;
  assert(info.requireCode());
  saved.version = 100;
  assert(!saved.valid());
  std::cout << "WLAN modes, draft, persistence and host validation passed.\n";
}
