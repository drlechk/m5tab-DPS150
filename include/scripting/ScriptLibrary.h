#pragma once
#include "scripting/VoltageScript.h"
#include <cstdio>
#include <mutex>
#include <string>

namespace dps {
struct ScriptEntry {
  std::string name, source;
  bool modified = false;
  uint32_t revision() const {
    // Detect stale edits from another browser, including across restarts.
    uint32_t hash = 2166136261u;
    for (unsigned char c : name + "\n" + source) hash = (hash ^ c) * 16777619u;
    return hash;
  }
};

class ScriptLibrary {
 public:
  static constexpr unsigned presets = unsigned(Shape::Count), slots = presets + 6;
  static constexpr size_t nameBytes = 24;
  static ScriptEntry factory(unsigned id, bool germanName) {
    if (id >= presets) return {};
    const char* names[] = {de::sine, de::triangle, de::square, de::rise, de::fall, de::steps};
    std::string source = id < unsigned(Shape::Rise) ? "repeat\n" : "once\n";
    source += VoltageScript::shapes[id];
    return {germanName ? names[id] : english(names[id]), source + " 0.00 1.00 0.10"};
  }
  static bool validName(std::string_view name) {
    if (name.empty() || name.size() > nameBytes || name.front() == ' ' || name.back() == ' ') return false;
    for (size_t j = 0; j < name.size(); ++j) {
      unsigned char c = name[j];
      if (c >= 32 && c <= 126) continue;
      if (c != 0xc3 || ++j == name.size() || !strchr("\x84\x96\x9c\xa4\xb6\xbc\x9f", name[j]) || !name[j])
        return false;
    }
    return true;
  }
  // Mount before starting the HTTP and UI tasks. Ignore incomplete or invalid files.
  void load(const char* root) {
    directory = root;
    std::string data(VoltageScript::maxBytes + nameBytes + 2, '\0');
    for (unsigned id = 0; id < slots; ++id) {
      FILE* f = fopen(path(id).c_str(), "rb");
      if (!f) continue;
      auto n = fread(data.data(), 1, data.size(), f);
      bool ok = !ferror(f) && n < data.size();
      fclose(f);
      auto sep = data.find('\n');
      if (!ok || sep >= n || !validName(std::string_view(data.data(), sep))) continue;
      ScriptEntry item{data.substr(0, sep), data.substr(sep + 1, n - sep - 1), true};
      VoltageScript script;
      if (!script.compile(item.source)) entries[id] = std::move(item);
    }
  }
  ScriptEntry get(unsigned id, bool germanName = true) {
    std::lock_guard guard(lock);
    if (id >= slots) return {};
    return entries[id].modified ? entries[id] : factory(id, germanName);
  }
  bool mounted() const { return !directory.empty(); }
  // Set during boot, before starting the HTTP server.
  void unavailable(const char* reason) { failure = reason; }
  const char* status() const { return mounted() ? "ready" : failure; }
  // The HTTP server is the sole writer. Publish the change only after atomic rename.
  const char* change(unsigned id, uint32_t revision, ScriptEntry item) {
    if (!mounted()) return de::scriptErrorUnavailable;
    if (id >= slots || get(id).revision() != revision) return de::scriptErrorStale;
    auto file = path(id);
    if (item.modified) {
      VoltageScript script;
      if (!validName(item.name))
        return de::scriptErrorName;
      if (script.compile(item.source)) return de::scriptErrorInvalid;
      auto data = item.name + "\n" + item.source;
      auto tmp = directory + "/draft";
      FILE* f = fopen(tmp.c_str(), "wb");
      if (!f) return de::scriptErrorWrite;
      bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
      if (fclose(f) || !ok || rename(tmp.c_str(), file.c_str())) return de::scriptErrorSave;
    } else if (get(id).modified && remove(file.c_str()))
      return de::scriptErrorDelete;
    std::lock_guard guard(lock);
    entries[id] = std::move(item);
    return nullptr;
  }

 private:
  const char* failure = "unavailable";
  std::string path(unsigned id) const { return directory + "/prog" + std::to_string(id); }
  std::mutex lock;
  std::string directory;
  ScriptEntry entries[slots];
};
inline ScriptLibrary scripts;
}  // namespace dps
