#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "config/json.hpp"

// niri's state as its IPC event stream describes it: workspaces, windows and keyboard
// layouts, kept the way Waybar's niri backend keeps them. apply() takes one event line.
namespace nbar::niri {

struct Workspace {
  std::uint64_t id = 0;
  std::uint32_t idx = 0;
  std::optional<std::string> name;
  std::string output;
  bool urgent = false, active = false, focused = false;
  std::optional<std::uint64_t> active_window;
  friend constexpr bool operator==(const Workspace&, const Workspace&) = default;
};

struct Window {
  std::uint64_t id = 0;
  std::string title, app_id;
  std::optional<std::uint64_t> workspace;
  bool focused = false;
  std::int64_t column = 0;  // 1-based scrolling-layout column; 0 when floating or unknown
  friend constexpr bool operator==(const Window&, const Window&) = default;
};

struct State {
  std::vector<Workspace> workspaces;  // sorted by output, then idx (Waybar's order)
  std::vector<Window> windows;
  std::vector<std::string> layouts;   // xkb descriptions, e.g. "English (US)"
  std::uint32_t layout = 0;
  friend constexpr bool operator==(const State&, const State&) = default;

  [[nodiscard]] constexpr const Window* window(std::uint64_t id) const {
    const auto it = std::ranges::find(windows, id, &Window::id);
    return it == windows.end() ? nullptr : &*it;
  }
  [[nodiscard]] constexpr const std::string* current_layout() const {
    return layout < layouts.size() ? &layouts[layout] : nullptr;
  }
};

namespace detail {

[[nodiscard]] constexpr std::optional<std::uint64_t> id_of(const json::Value* v) {
  if (!v || !v->number()) return std::nullopt;
  const auto n = v->number()->integer();
  if (!n || *n < 0) return std::nullopt;
  return static_cast<std::uint64_t>(*n);
}

// An id that may be null: nullopt inside means null, the outer nullopt means malformed.
[[nodiscard]] constexpr std::optional<std::optional<std::uint64_t>> nullable_id(const json::Value* v) {
  if (v && std::holds_alternative<std::nullptr_t>(v->v)) return std::optional<std::uint64_t>{};
  const auto id = id_of(v);
  if (!id) return std::nullopt;
  return std::optional{*id};
}

[[nodiscard]] constexpr bool flag(const json::Value& o, std::string_view key) {
  const auto* v = o.find(key);
  return v && v->boolean() && *v->boolean();
}

// A string that niri may send as null (titles and app ids); null reads as empty.
[[nodiscard]] constexpr std::string text(const json::Value& o, std::string_view key) {
  const auto* v = o.find(key);
  return v && v->string() ? *v->string() : std::string{};
}

[[nodiscard]] constexpr std::optional<Workspace> workspace(const json::Value& o) {
  const auto id = id_of(o.find("id"));
  const auto idx = id_of(o.find("idx"));
  const auto active_window = nullable_id(o.find("active_window_id"));
  if (!id || !idx || *idx > 0xFFFFFFFF || !active_window) return std::nullopt;
  Workspace w{*id, static_cast<std::uint32_t>(*idx), {}, text(o, "output"), flag(o, "is_urgent"),
              flag(o, "is_active"), flag(o, "is_focused"), *active_window};
  if (const auto* n = o.find("name"); n && n->string()) w.name = *n->string();
  return w;
}

// layout.pos_in_scrolling_layout is [column, row], or null for a floating window.
[[nodiscard]] constexpr std::int64_t column_of(const json::Value* layout) {
  const auto* pos = layout ? layout->find("pos_in_scrolling_layout") : nullptr;
  if (!pos || !pos->array() || pos->array()->empty() || !pos->array()->front().number()) return 0;
  return pos->array()->front().number()->integer().value_or(0);
}

[[nodiscard]] constexpr std::optional<Window> window(const json::Value& o) {
  const auto id = id_of(o.find("id"));
  const auto ws = nullable_id(o.find("workspace_id"));
  if (!id || !ws) return std::nullopt;
  return Window{*id, text(o, "title"), text(o, "app_id"), *ws, flag(o, "is_focused"), column_of(o.find("layout"))};
}

constexpr void sort(std::vector<Workspace>& ws) {
  std::ranges::sort(ws, {}, [](const Workspace& w) { return std::pair{std::string_view{w.output}, w.idx}; });
}

}  // namespace detail

enum class Applied : std::uint8_t { changed, unchanged, malformed };

// One line of the event stream. Events this bar does not use, the request's {"Ok": ...}
// reply and unknown future events are unchanged; a known event with missing fields is
// malformed and leaves the state as it was.
[[nodiscard]] constexpr Applied apply(State& s, std::string_view line) {
  const auto doc = json::parse(line);
  if (!doc || !doc->object() || doc->object()->size() != 1) return Applied::malformed;
  const auto& [kind, ev] = doc->object()->front();
  if (!ev.object() && kind != "Ok") return Applied::malformed;
  const State before = s;
  State next = s;

  if (kind == "WorkspacesChanged") {
    const auto* list = ev.find("workspaces");
    if (!list || !list->array()) return Applied::malformed;
    next.workspaces.clear();
    for (const auto& item : *list->array()) {
      auto w = detail::workspace(item);
      if (!w) return Applied::malformed;
      next.workspaces.push_back(std::move(*w));
    }
    detail::sort(next.workspaces);
  } else if (kind == "WorkspaceActivated") {
    const auto id = detail::id_of(ev.find("id"));
    if (!id) return Applied::malformed;
    const auto it = std::ranges::find(next.workspaces, *id, &Workspace::id);
    if (it == next.workspaces.end()) return Applied::unchanged;
    const std::string output = it->output;
    const bool focused = detail::flag(ev, "focused");
    for (auto& w : next.workspaces) {
      if (w.output == output) w.active = w.id == *id;
      if (focused) w.focused = w.id == *id;
    }
  } else if (kind == "WorkspaceActiveWindowChanged") {
    const auto id = detail::id_of(ev.find("workspace_id"));
    const auto window = detail::nullable_id(ev.find("active_window_id"));
    if (!id || !window) return Applied::malformed;
    for (auto& w : next.workspaces)
      if (w.id == *id) w.active_window = *window;
  } else if (kind == "WorkspaceUrgencyChanged") {
    const auto id = detail::id_of(ev.find("id"));
    if (!id) return Applied::malformed;
    for (auto& w : next.workspaces)
      if (w.id == *id) w.urgent = detail::flag(ev, "urgent");
  } else if (kind == "WindowsChanged") {
    const auto* list = ev.find("windows");
    if (!list || !list->array()) return Applied::malformed;
    next.windows.clear();
    for (const auto& item : *list->array()) {
      auto w = detail::window(item);
      if (!w) return Applied::malformed;
      next.windows.push_back(std::move(*w));
    }
  } else if (kind == "WindowOpenedOrChanged") {
    const auto* item = ev.find("window");
    auto w = item ? detail::window(*item) : std::nullopt;
    if (!w) return Applied::malformed;
    if (w->focused)
      for (auto& other : next.windows) other.focused = false;
    const auto it = std::ranges::find(next.windows, w->id, &Window::id);
    if (it == next.windows.end()) next.windows.push_back(std::move(*w));
    else *it = std::move(*w);
  } else if (kind == "WindowClosed") {
    const auto id = detail::id_of(ev.find("id"));
    if (!id) return Applied::malformed;
    std::erase_if(next.windows, [&](const Window& w) { return w.id == *id; });
  } else if (kind == "WindowFocusChanged") {
    const auto id = detail::nullable_id(ev.find("id"));
    if (!id) return Applied::malformed;
    for (auto& w : next.windows) w.focused = *id && w.id == **id;
  } else if (kind == "WindowLayoutsChanged") {
    // [[id, layout], ...]
    const auto* changes = ev.find("changes");
    if (!changes || !changes->array()) return Applied::malformed;
    for (const auto& c : *changes->array()) {
      const auto* pair = c.array();
      if (!pair || pair->size() != 2) return Applied::malformed;
      const auto id = detail::id_of(&(*pair)[0]);
      if (!id) return Applied::malformed;
      for (auto& w : next.windows)
        if (w.id == *id) w.column = detail::column_of(&(*pair)[1]);
    }
  } else if (kind == "KeyboardLayoutsChanged") {
    const auto* layouts = ev.find("keyboard_layouts");
    const auto* names = layouts ? layouts->find("names") : nullptr;
    const auto current = layouts ? detail::id_of(layouts->find("current_idx")) : std::nullopt;
    if (!names || !names->array() || !current || *current > 0xFFFFFFFF) return Applied::malformed;
    next.layouts.clear();
    for (const auto& n : *names->array()) {
      if (!n.string()) return Applied::malformed;
      next.layouts.push_back(*n.string());
    }
    next.layout = static_cast<std::uint32_t>(*current);
  } else if (kind == "KeyboardLayoutSwitched") {
    const auto idx = detail::id_of(ev.find("idx"));
    if (!idx || *idx > 0xFFFFFFFF) return Applied::malformed;
    next.layout = static_cast<std::uint32_t>(*idx);
  } else {
    return Applied::unchanged;
  }
  s = std::move(next);
  return s == before ? Applied::unchanged : Applied::changed;
}

}  // namespace nbar::niri
