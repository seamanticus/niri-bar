#pragma once

#include <algorithm>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "config/json.hpp"
#include "config/map.hpp"
#include "wl/protocol.hpp"

// The top level of a Waybar config: one bar object whose keys are either bar settings or
// module sections ("clock", "custom/crypto", ...).
namespace nbar::config {

enum class Position : std::uint8_t { top, bottom };

struct Bar {
  wl::Layer layer = wl::Layer::top;
  Position position = Position::top;
  std::optional<std::int32_t> height;  // unset: sized to the content
  std::int32_t spacing = 0;
  bool fixed_center = true;
  bool exclusive = true;
  std::vector<std::string> modules_left, modules_center, modules_right;
};

struct Config {
  Bar bar;
  json::Value::Object sections;  // every key that is not a bar setting, in file order

  [[nodiscard]] constexpr const json::Value* section(std::string_view name) const {
    const auto it = std::ranges::find(sections, name, &json::Member::key);
    return it == sections.end() ? nullptr : &it->value;
  }
};

// Errors stop the load; warnings name keys that will be ignored.
[[nodiscard]] constexpr std::expected<Config, Diagnostic> load(std::string_view text,
                                                               std::vector<Diagnostic>& warnings) {
  auto doc = json::parse(text);
  if (!doc) return std::unexpected{doc.error()};
  if (doc->array())
    return std::unexpected{Diagnostic{doc->line, doc->column, "a list of bars is not supported; use one bar object"}};
  const auto* top = doc->object();
  if (!top) return std::unexpected{Diagnostic{doc->line, doc->column, "expected the bar object"}};

  json::Value::Object bar_members;
  Config c;
  for (const auto& m : *top) {
    if (has_field<Bar>(m.key)) bar_members.push_back(m);
    else c.sections.push_back(m);
  }
  const json::Value settings{std::move(bar_members), doc->line, doc->column};
  auto bar = read<Bar>(settings, "bar", warnings);
  if (!bar) return std::unexpected{bar.error()};
  c.bar = std::move(*bar);
  if (c.bar.height && (*c.bar.height < 1 || *c.bar.height > 1000)) {
    const auto* h = doc->find("height");
    return std::unexpected{Diagnostic{h->line, h->column, "bar.height: expected 1 to 1000"}};
  }
  if (c.bar.spacing < 0 || c.bar.spacing > 1000) {
    const auto* s = doc->find("spacing");
    return std::unexpected{Diagnostic{s->line, s->column, "bar.spacing: expected 0 to 1000"}};
  }

  // A section is used when a modules-* list or a group's "modules" names it.
  std::vector<std::string_view> used;
  for (const auto* list : {&c.bar.modules_left, &c.bar.modules_center, &c.bar.modules_right})
    for (const auto& name : *list) used.push_back(name);
  for (const auto& s : c.sections) {
    if (!s.key.starts_with("group/")) continue;
    if (const auto* mods = s.value.find("modules"); mods && mods->array())
      for (const auto& item : *mods->array())
        if (item.string()) used.push_back(*item.string());
  }
  for (const auto& s : c.sections) {
    if (s.key == "include")
      warnings.push_back({s.value.line, s.value.column, "\"include\" is not supported; its files are not read"});
    else if (std::ranges::find(used, s.key) == used.end())
      warnings.push_back({s.value.line, s.value.column, "section \"" + s.key + "\" is not in any modules list"});
  }
  return c;
}

}  // namespace nbar::config
