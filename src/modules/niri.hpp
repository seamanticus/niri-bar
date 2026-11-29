#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "config/json.hpp"
#include "format.hpp"
#include "modules/modules.hpp"
#include "niri/state.hpp"
#include "niri/xkb.hpp"
#include "text/markup.hpp"

// niri/workspaces, niri/window and niri/language: what each shows on one output, as Waybar's
// niri modules compute it from the same state.
namespace nbar::modules {

// Workspace buttons act on their own (a click focuses the workspace), so this module takes
// no click commands. "on-click": "activate" is the Hyprland spelling of that default and is
// accepted for compatibility.
struct WorkspacesConfig {
  std::optional<std::string> format;  // {value} {name} {index} {output} {icon}
  json::Value format_icons;
  bool all_outputs = false;
  bool disable_click = false;
  std::optional<std::string> on_click;
};

struct WindowConfig : LabelKeys {
  bool separate_outputs = false;
  bool show_empty = false;
  bool icon = false;  // app icons are not drawn; accepted so the key does not warn
  std::optional<std::int32_t> icon_size;
  json::Value rewrite;  // regex rules: not supported; a non-empty object warns at load
};

struct LanguageConfig : LabelKeys {};

// One workspace button: its CSS identity, its text and the workspace a click focuses.
struct WorkspaceButton {
  std::uint64_t id;
  std::string css_id;  // niri-workspace-<name>
  std::vector<std::string> classes;
  std::string text;
  friend constexpr bool operator==(const WorkspaceButton&, const WorkspaceButton&) = default;
};

[[nodiscard]] constexpr std::string workspace_value(const niri::Workspace& w) {
  return w.name ? *w.name : format::plain(*json::Number::make(w.idx, 0));
}

// Waybar's niri getIcon: urgent, active, focused, empty, then by name, by index, default.
[[nodiscard]] constexpr std::string workspace_icon(const json::Value& icons, const niri::Workspace& w,
                                                   const std::string& value) {
  if (!icons.object()) return value;
  const auto pick = [&](std::string_view key) -> std::optional<std::string> {
    const auto* v = icons.find(key);
    if (v && v->string()) return *v->string();
    return std::nullopt;
  };
  const std::pair<bool, std::string_view> states[] = {
      {w.urgent, "urgent"}, {w.active, "active"}, {w.focused, "focused"}, {!w.active_window, "empty"}};
  for (const auto& [on, key] : states)
    if (on)
      if (auto s = pick(key)) return *s;
  if (w.name)
    if (auto s = pick(*w.name)) return *s;
  if (auto s = pick(format::plain(*json::Number::make(w.idx, 0)))) return *s;
  return pick("default").value_or(value);
}

// The buttons a bar on `output` shows, in Waybar's order (by output, then index).
[[nodiscard]] constexpr std::vector<WorkspaceButton> workspace_buttons(const niri::State& s,
                                                                       const WorkspacesConfig& cfg,
                                                                       const format::Template& fmt,
                                                                       std::string_view output) {
  std::vector<WorkspaceButton> out;
  for (const auto& w : s.workspaces) {
    if (!cfg.all_outputs && w.output != output) continue;
    const auto value = workspace_value(w);
    WorkspaceButton b{w.id, "niri-workspace-" + value, {}, {}};
    const std::pair<bool, std::string_view> classes[] = {{w.focused, "focused"},
                                                         {w.active, "active"},
                                                         {w.urgent, "urgent"},
                                                         {!w.active_window, "empty"},
                                                         {w.output == output, "current_output"}};
    for (const auto& [on, cls] : classes)
      if (on) b.classes.emplace_back(cls);
    b.text = (fmt.render(
        [&](std::string_view f) -> format::Arg {
          if (f == "icon") return workspace_icon(cfg.format_icons, w, value);
          if (f == "name") return markup::escape(w.name.value_or(""));
          if (f == "index") return *json::Number::make(w.idx, 0);
          if (f == "output") return w.output;
          return markup::escape(value);  // {} and {value}
        },
        [](const std::string&) { return std::string{}; }));
    out.push_back(std::move(b));
  }
  return out;
}

// What niri/window shows on `output`: the text (empty hides the module) and the classes
// Waybar puts on the bar's window: empty when the workspace has no window, solo when the
// window is alone on it.
struct WindowView {
  std::string text;
  std::vector<std::string> bar_classes;
  friend constexpr bool operator==(const WindowView&, const WindowView&) = default;
};

[[nodiscard]] constexpr WindowView window_view(const niri::State& s, const WindowConfig& cfg,
                                               const format::Template& fmt, std::string_view output) {
  const auto ws = std::ranges::find_if(s.workspaces, [&](const niri::Workspace& w) {
    return cfg.separate_outputs ? w.active && w.output == output : w.focused;
  });
  const niri::Window* win = ws != s.workspaces.end() && ws->active_window ? s.window(*ws->active_window) : nullptr;
  WindowView v;
  if (ws == s.workspaces.end() || !ws->active_window) v.bar_classes.emplace_back("empty");
  std::int64_t col = -1, max_col = -1;
  if (win) {
    col = win->column;
    bool solo = true;
    for (const auto& other : s.windows) {
      if (other.workspace != win->workspace) continue;
      max_col = std::max(max_col, other.column);
      if (other.id != win->id) solo = false;
    }
    if (solo) v.bar_classes.emplace_back("solo");
  }
  if (!win && !cfg.show_empty) return v;
  v.text = (fmt.render(
      [&](std::string_view f) -> format::Arg {
        if (f == "app_id") return win ? markup::escape(win->app_id) : std::string{};
        if (f == "col") return *json::Number::make(col, 0);
        if (f == "max_col") return *json::Number::make(max_col, 0);
        return win ? markup::escape(win->title) : std::string{};  // {} and {title}
      },
      [](const std::string&) { return std::string{}; }));
  return v;
}

// niri/language: {long} {short} {shortDescription} {variant}; a bare {} is {long}, as fmt
// gives named arguments positionally. Empty when niri has not reported the layouts.
[[nodiscard]] constexpr std::string language_text(const niri::State& s, const std::vector<niri::Layout>& registry,
                                                  const format::Template& fmt) {
  const auto* description = s.current_layout();
  if (!description) return {};
  const auto layout = niri::find_layout(registry, *description).value_or(niri::Layout{*description, "", "", ""});
  const auto text = fmt.render(
      [&](std::string_view f) -> format::Arg {
        if (f == "short") return layout.name;
        if (f == "shortDescription") return layout.brief;
        if (f == "variant") return layout.variant;
        return layout.description;  // {} and {long}
      },
      [](const std::string&) { return std::string{}; });
  // Waybar trims the result.
  const auto first = text.find_first_not_of(" \t\n");
  if (first == text.npos) return {};
  return text.substr(first, text.find_last_not_of(" \t\n") - first + 1);
}

}  // namespace nbar::modules
