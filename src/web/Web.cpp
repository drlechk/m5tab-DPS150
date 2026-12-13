#include "App.h"
#include <Arduino.h>
#include <esp_http_server.h>
#include <page.h>
#include "web/ScriptApi.h"

namespace dps {
namespace {
bool header(httpd_req_t* r, const char* key, const char* expected) {
  char buf[64];
  return httpd_req_get_hdr_value_str(r, key, buf, sizeof(buf)) == ESP_OK && !strcmp(buf, expected);
}
esp_err_t indexPage(httpd_req_t* r) {
  httpd_resp_set_type(r, "text/html; charset=utf-8");
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  httpd_resp_set_hdr(r, "X-Frame-Options", "DENY");
  return httpd_resp_send(r, page, sizeof(page) - 1);
}
esp_err_t status(httpd_req_t* r) {
  char query[64], cursor[16];
  uint32_t since = 0;
  if (httpd_req_get_url_query_str(r, query, sizeof(query)) == ESP_OK &&
      httpd_query_key_value(query, "since", cursor, sizeof(cursor)) == ESP_OK)
    integer(cursor, since);

  // The HTTP server is single-threaded. Copy before formatting or sending.
  static Sample samples[64];
  State s;
  size_t count = device.copy(samples, 64, since, s);
  auto local = [en = header(r, "X-DPS-Language", "en")](const char* text) {
    return en ? english(text) : text;
  };
  char buf[1536];
  int n = snprintf(
      buf, sizeof(buf),
      "{\"codeRequired\":%d,\"usb\":\"%s\",\"connection\":\"%s\",\"usbId\":\"%04X:%04X\",\"usbError\":%d,"
      "\"session\":%lu,\"seq\":%lu,\"online\":%d,\"busy\":%d,\"message\":\"%s\","
      "\"mv\":%d,\"ma\":%d,\"ovp\":%d,\"ocp\":%d,\"maxV\":%d,\"maxI\":%d,"
      "\"output\":%d,\"mode\":\"%s\",\"fault\":\"%s\",\"canEnable\":%d,\"canDisable\":%d,"
      "\"hz\":%.1f,\"input\":%.3f,\"temp\":%.1f,\"ah\":%.6f,\"wh\":%.6f,"
      "\"v\":%.4f,\"i\":%.5f,\"w\":%.4f,\"running\":%d,\"waitingPin\":%d,\"sine\":[%d,%d,%d],\"shape\":%u,"
      "\"repeat\":%d,\"pc\":%d,\"presets\":[",
      network.snapshot().requireCode(), local(s.usbLabel()), local(s.connection()), s.usb.vid, s.usb.pid,
      s.usb.error, (unsigned long)s.session, (unsigned long)s.seq, s.online, s.busy, local(s.message), s.mv,
      s.ma, s.ovp, s.ocp, s.limit(Voltage), s.limit(Current), s.output, s.mode ? "CV" : "CC", s.fault(),
      s.allows({Output, 1}), s.allows({Output, 0}), s.hz, s.input, s.temp, s.ah, s.wh, s.live.v, s.live.i,
      s.live.w, s.running, s.waitingPin, s.program.low, s.program.high, s.program.mhz,
      unsigned(s.program.shape), !s.program.single(), s.pcControl());
  if (n < 0 || n > int(sizeof(buf)) - 180) return ESP_FAIL;
  for (int j = 0; j < 6; ++j)
    n += snprintf(buf + n, sizeof(buf) - n, "%s[%d,%d]", j ? "," : "", s.presets[j].mv, s.presets[j].ma);
  n += snprintf(buf + n, sizeof(buf) - n, "],\"samples\":[");
  httpd_resp_set_type(r, "application/json");
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  for (size_t j = 0; j < count; ++j) {
    if (n > int(sizeof(buf)) - 80) {
      if (httpd_resp_send_chunk(r, buf, n) != ESP_OK) return ESP_FAIL;
      n = 0;
    }
    const auto& a = samples[j];
    n += snprintf(buf + n, sizeof(buf) - n, "%s[%lu,%.4f,%.5f,%.4f]", j ? "," : "", (unsigned long)a.ms, a.v,
                  a.i, a.w);
  }
  memcpy(buf + n, "]}", 2);
  if (httpd_resp_send_chunk(r, buf, n + 2) != ESP_OK) return ESP_FAIL;
  return httpd_resp_send_chunk(r, nullptr, 0);
}
esp_err_t control(httpd_req_t* r) {
  // Both active interfaces. Require a non-simple request header to prevent cross-site forms.
  auto net = network.snapshot();
  char host[24]{};
  if (httpd_req_get_hdr_value_str(r, "Host", host, sizeof(host)) != ESP_OK || !net.acceptsHost(host) ||
      !header(r, "X-DPS-Control", "1"))
    return httpd_resp_send_err(r, HTTPD_403_FORBIDDEN, "Zugriff verweigert");
  if (net.requireCode() && !header(r, "X-DPS-Code", net.code))
    return httpd_resp_send_err(r, HTTPD_403_FORBIDDEN, "Web-Code am Tab5 prüfen");
  const bool script = !strcmp(r->uri, "/api/scripts");
  if (!r->content_len || r->content_len > (script ? VoltageScript::maxBytes + 80 : 40))
    return httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, "Ungültige Länge");
  std::string body(r->content_len, '\0');
  for (size_t pos = 0; pos < r->content_len;) {
    int n = httpd_req_recv(r, body.data() + pos, r->content_len - pos);
    if (n <= 0) return ESP_FAIL;
    pos += n;
  }
  if (script) {
    auto result = scriptRequest(body, scripts, device, header(r, "X-DPS-Language", "en"));
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    if (result.status == 400) httpd_resp_set_status(r, "400 Bad Request");
    if (result.status == 409) httpd_resp_set_status(r, "409 Conflict");
    if (result.status == 202) httpd_resp_set_status(r, "202 Accepted");
    httpd_resp_set_type(r, result.status >= 400 ? "text/plain; charset=utf-8" : "application/json");
    return httpd_resp_send(r, result.body.data(), result.body.size());
  }
  Request request;
  if (!parseRequest(body, request)) return httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, "Ungültige Eingabe");
  const auto cmd = request.command;
  bool accepted;
  if (cmd.reg == SaveSlot || cmd.reg == LoadSlot)
    accepted = device.memory(request.session, cmd.value - 1, {request.mv, request.ma}, cmd.reg == SaveSlot);
  else if (cmd.reg == RunProgram)
    accepted = device.startProgram(request.session,
                                   {cmd.value, request.mv, request.ma, request.shape, request.playback});
  else if (cmd.reg == StopProgram)
    accepted = device.stopProgram(request.session);
  else
    accepted = device.submit(cmd, request.session, request.mv, request.ma);
  if (!accepted) {
    httpd_resp_set_status(r, "409 Conflict");
    return httpd_resp_sendstr(r, "Gerät oder Wert nicht verfügbar");
  }
  httpd_resp_set_status(r, "202 Accepted");
  return httpd_resp_sendstr(r, "OK");
}
}  // namespace
bool startHttp() {
  httpd_handle_t server = nullptr;
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.stack_size = 16384;
  config.lru_purge_enable = true;
  config.recv_wait_timeout = 2;
  config.send_wait_timeout = 2;
  if (httpd_start(&server, &config) != ESP_OK) return false;
  const httpd_uri_t paths[] = {{"/", HTTP_GET, indexPage, nullptr},
                               {"/api/state", HTTP_GET, status, nullptr},
                               {"/api/scripts", HTTP_POST, control, nullptr},
                               {"/api/control", HTTP_POST, control, nullptr}};
  for (auto& path : paths)
    if (httpd_register_uri_handler(server, &path) != ESP_OK) return false;
  return true;
}
}  // namespace dps
