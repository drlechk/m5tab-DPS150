#pragma once

namespace dps {
// The controller publishes stable message pointers in the original API
// language. Translate at the tablet boundary only, never user data or SSIDs.
namespace en {
#define TEXT(id, value) inline constexpr char id[] = value;
#include "lang/en.inc"
#undef TEXT
}
namespace de {
#define TEXT(id, value) inline constexpr char id[] = value;
#include "lang/de.inc"
#undef TEXT
}
inline bool german = false;  // UI task only
bool saveLanguage(bool useGerman);
#define UI(id) (german ? de::id : en::id)
inline const char* translate(const char* message) {
  if (german) return message;
#define TEXT(id, value) if (message == de::id) return en::id;
#include "lang/de.inc"
#undef TEXT
  return message;
}
}  // namespace dps
