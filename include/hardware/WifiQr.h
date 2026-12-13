#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace dps::wifiqr {
struct Credentials {
  char ssid[33]{};
  char password[65]{};
  bool hidden = false;
};
enum class ParseResult { Valid, NotWifi, Invalid, Unsupported };

// ZXing WIFI: format (also used by Android/iOS). Bounded byte lengths match
// the STA API; backslash quoting is decoded before validating those lengths.
// Failure never changes the destination. No payload is logged.
inline ParseResult parse(const uint8_t* bytes, size_t length, Credentials& destination) {
  if (!bytes || length < 5 || std::memcmp(bytes, "WIFI:", 5)) return ParseResult::NotWifi;
  if (length > 1024 || std::memchr(bytes, 0, length)) return ParseResult::Invalid;
  Credentials value;
  char auth[24]{};
  unsigned seen = 0;
  bool enterprise = false;
  size_t pos = 5;
  while (pos < length) {
    if (bytes[pos] == ';') {
      ++pos;
      continue;
    }
    const size_t keyStart = pos;
    while (pos < length && bytes[pos] != ':' && bytes[pos] != ';') ++pos;
    if (pos == length || bytes[pos] != ':') return ParseResult::Invalid;
    const std::string_view key(reinterpret_cast<const char*>(bytes + keyStart), pos - keyStart);
    ++pos;
    char field[129]{};
    size_t count = 0;
    while (pos < length && bytes[pos] != ';') {
      uint8_t c = bytes[pos++];
      if (c == '\\') {
        if (pos == length) return ParseResult::Invalid;
        c = bytes[pos++];
      }
      if (count + 1 >= sizeof(field)) return ParseResult::Invalid;
      field[count++] = char(c);
    }
    if (pos == length) return ParseResult::Invalid;  // unfinished field
    ++pos;
    unsigned bit = key == "S" ? 1 : key == "P" ? 2 : key == "T" ? 4 : key == "H" ? 8 : 0;
    if (bit && (seen & bit)) return ParseResult::Invalid;
    seen |= bit;
    if (key == "S") {
      if (!count || count > 32) return ParseResult::Invalid;
      std::memcpy(value.ssid, field, count + 1);
    } else if (key == "P") {
      if (count > 64) return ParseResult::Invalid;
      std::memcpy(value.password, field, count + 1);
    } else if (key == "T") {
      if (count >= sizeof(auth)) return ParseResult::Unsupported;
      std::memcpy(auth, field, count + 1);
    } else if (key == "H") {
      if (!std::strcmp(field, "true"))
        value.hidden = true;
      else if (count && std::strcmp(field, "false"))
        return ParseResult::Unsupported;
    } else if (key == "E" || key == "I" || key == "A" || key == "PH2") {
      enterprise = true;
    }
  }
  if (!(seen & 1)) return ParseResult::Invalid;
  if (enterprise) return ParseResult::Unsupported;
  const bool open = !auth[0] || !std::strcmp(auth, "nopass");
  if (!open && std::strcmp(auth, "WPA") && std::strcmp(auth, "WPA2") && std::strcmp(auth, "WPA3") &&
      std::strcmp(auth, "SAE"))
    return ParseResult::Unsupported;
  const auto n = std::strlen(value.password);
  if (open) {
    if (n) return ParseResult::Invalid;
  } else {
    if (n < 8) return ParseResult::Invalid;
    if (n == 64) {
      for (char c : std::string_view(value.password, n))
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
          return ParseResult::Invalid;
      if (!std::strcmp(auth, "SAE") || !std::strcmp(auth, "WPA3")) return ParseResult::Invalid;
    }
  }
  destination = value;
  return ParseResult::Valid;
}
}  // namespace dps::wifiqr
