#pragma once
#include "control/Controller.h"
#include "scripting/ScriptLibrary.h"
#include "web/WebCommand.h"

namespace dps {
struct ScriptReply {
  int status;
  std::string body;
};

inline std::string quotedText(std::string_view text) {
  std::string result = "\"";
  for (char c : text) {
    if (c == '\n')
      result += "\\n";
    else if (c == '\r')
      result += "\\r";
    else if (c == '\t')
      result += "\\t";
    else if (static_cast<unsigned char>(c) >= 32) {
      if (c == '"' || c == '\\') result += '\\';
      result += c;
    }
  }
  return result + '"';
}

inline std::string scriptList(ScriptLibrary& library) {
  std::string json = "{\"writable\":" + std::to_string(library.mounted()) +
                     ",\"storage\":" + quotedText(library.status()) + ",\"items\":[";
  for (unsigned i = 0; i < ScriptLibrary::slots; ++i) {
    auto entry = library.get(i);
    if (i) json += ',';
    json += "{\"name\":" + quotedText(entry.name) + ",\"english\":" + quotedText(library.get(i, false).name) +
            ",\"source\":" + quotedText(entry.source) + ",\"revision\":" + std::to_string(entry.revision()) +
            ",\"modified\":" + std::to_string(entry.modified) + "}";
  }
  return json + "]}";
}

inline ScriptReply scriptRequest(std::string_view body, ScriptLibrary& library, Controller& controller,
                                 bool useEnglish = false) {
  auto local = [useEnglish](const char* text) { return useEnglish ? english(text) : text; };
  auto take = [](std::string_view& text, char delimiter) {
    auto pos = text.find(delimiter);
    auto value = text.substr(0, pos);
    text.remove_prefix(pos == text.npos ? text.size() : pos + 1);
    return value;
  };
  if (body == "list") return {200, scriptList(library)};
  auto header = take(body, '\n');
  auto op = take(header, ',');
  uint32_t id = 0, revision = 0;
  if (op == "save" || op == "reset") {
    if (!integer(take(header, ','), id) || !integer(header, revision) || id >= ScriptLibrary::slots)
      return {400, local(de::scriptErrorSlot)};
    if (controller.snapshot().busy) return {409, local(de::scriptErrorBusy)};
    if (op == "reset") {
      if (!body.empty()) return {400, local(de::scriptErrorInput)};
      if (auto error = library.change(id, revision, {})) return {409, local(error)};
      return {200, scriptList(library)};
    }
  } else if (op == "run") {
    if (!integer(header, id)) return {400, local(de::scriptErrorSession)};
  } else if (op != "check" || !header.empty())
    return {400, local(de::scriptErrorInput)};
  auto name = op == "save" ? take(body, '\n') : std::string_view{};
  VoltageScript plan;
  if (auto error = plan.compile(body))
    return {400, (useEnglish ? "Line " : "Zeile ") + std::to_string(error.line) + " · " + local(error.message)};
  if (op == "save") {
    if (auto error = library.change(id, revision, {std::string(name), std::string(body), true}))
      return {409, local(error)};
    return {200, scriptList(library)};
  }
  if (op == "run") {
    if (!controller.startScript(id, plan)) return {409, local(de::scriptErrorProtection)};
    return {202, "{}"};
  }
  std::string json =
      "{\"ms\":" + std::to_string(plan.duration()) + ",\"cycles\":" + std::to_string(plan.repeats()) +
      ",\"waits\":" + std::to_string(plan.waits()) + ",\"outputs\":" + std::to_string(plan.outputs()) +
      ",\"low\":" + std::to_string(plan.minimum()) + ",\"high\":" + std::to_string(plan.maximum()) +
      ",\"points\":[";
  for (int j = 0; j <= 160; ++j) {
    if (j) json += ',';
    json += std::to_string(plan.preview(j, 160));
  }
  return {200, json + "]}"};
}
}  // namespace dps
