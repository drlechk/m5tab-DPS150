#pragma once
#include "control/Protocol.h"
#include <charconv>
#include <string_view>

namespace dps {
inline bool integer(std::string_view text, uint32_t& result) {
  if (text.empty()) return false;
  auto last = text.data() + text.size();
  auto parsed = std::from_chars(text.data(), last, result);
  return parsed.ec == std::errc{} && parsed.ptr == last;
}
struct Request {
  Command command{};
  uint32_t session = 0;
  int mv = -1, ma = -1;
  Shape shape = Shape::Sine;
  Playback playback = Playback::Default;
};
// Local API operations, never forwarded as raw register addresses.
enum Operation { SaveSlot = 1, LoadSlot, RunProgram, StopProgram };
inline bool parseRequest(std::string_view text, Request& r) {
  uint32_t fields[7]{};
  size_t n = 0;
  for (;;) {
    auto sep = text.find(',');
    if (n == 7 || !integer(text.substr(0, sep), fields[n++])) return false;
    if (sep == text.npos) break;
    text.remove_prefix(sep + 1);
  }
  if (fields[1] > 255 || fields[2] > 30000 || fields[3] > 30000 || fields[4] > 5000) return false;
  const bool enabling = fields[1] == Output && fields[2] == 1;
  const bool pair = fields[1] == SaveSlot || fields[1] == LoadSlot;
  if (pair && (fields[2] < 1 || fields[2] > 6)) return false;
  if (fields[1] == StopProgram && fields[2] != 0) return false;
  if (fields[1] == RunProgram) {
    if (n < 5 || fields[6] > 1 || fields[5] >= unsigned(Shape::Count)) return false;
  } else if (n != (enabling || pair ? 5 : 3))
    return false;
  r.shape = Shape(fields[5]);
  r.playback = n < 7 ? Playback::Default : fields[6] ? Playback::Repeat : Playback::Once;
  r.session = fields[0];
  r.command = {uint8_t(fields[1]), int(fields[2])};
  r.mv = fields[3];
  r.ma = fields[4];
  return true;
}
}  // namespace dps
