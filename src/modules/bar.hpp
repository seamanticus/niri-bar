#pragma once

#include <sys/types.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "config/bar.hpp"
#include "config/map.hpp"
#include "format.hpp"
#include "layout.hpp"
#include "modules/modules.hpp"
#include "process.hpp"
#include "wl/client.hpp"
#include "modules/niri.hpp"
#include "niri/state.hpp"
#include "niri/xkb.hpp"

// The modules of one bar: built from the config, updated by the main loop, and turned into
// the widget tree the style and layout work on.
namespace nbar::modules {

struct Clock {
  Name name;
  ClockConfig cfg;
  format::Template fmt;
  bool seconds = false;
  std::string text;
};

struct Custom {
  Name name;
  CustomConfig cfg;
  format::Template fmt;
  std::optional<Child> child;
  LineBuffer lines;      // continuous mode
  std::string collected;  // interval mode: everything the run printed
  bool eof = false;
  std::optional<int> status;  // exit status once reaped
  std::time_t next_run = 0;   // interval mode
  std::optional<Output> output;
  bool failed = false;  // the last run exited non-zero: Waybar hides the module

  [[nodiscard]] bool continuous() const { return !cfg.interval; }
};

struct Group {
  Name name;
  GroupConfig cfg;
  std::vector<std::size_t> members;  // indices into Bar::modules
};

struct Workspaces {
  Name name;
  WorkspacesConfig cfg;
  format::Template fmt;
};

struct WindowTitle {
  Name name;
  WindowConfig cfg;
  format::Template fmt;
};

struct Language {
  Name name;
  LanguageConfig cfg;
  format::Template fmt;
};

using Module = std::variant<Clock, Custom, Group, Workspaces, WindowTitle, Language>;

struct Bar {
  config::Bar settings;
  std::vector<Module> modules;
  std::vector<std::size_t> left, center, right;  // top-level members of each section
  niri::State niri;                 // kept current from niri's event stream
  std::vector<niri::Layout> xkb;    // the layout registry, read when niri/language is used

  [[nodiscard]] bool uses_niri() const {
    return std::ranges::any_of(modules, [](const Module& m) {
      return std::holds_alternative<Workspaces>(m) || std::holds_alternative<WindowTitle>(m) ||
             std::holds_alternative<Language>(m);
    });
  }
  [[nodiscard]] bool uses_language() const {
    return std::ranges::any_of(modules, [](const Module& m) { return std::holds_alternative<Language>(m); });
  }
};

namespace detail {

template <class T>
[[nodiscard]] std::expected<T, config::Diagnostic> section(const config::Config& c, std::string_view key,
                                                            std::vector<config::Diagnostic>& warnings) {
  static const json::Value empty{json::Value::Object{}};
  const json::Value* v = c.section(key);
  return config::read<T>(v ? *v : empty, key, warnings);
}

[[nodiscard]] inline config::Diagnostic error_at(const config::Config& c, std::string_view key, std::string message) {
  const json::Value* v = c.section(key);
  return {v ? v->line : 1, v ? v->column : 1, std::string{key} + ": " + std::move(message)};
}

// The template, with every field checked against what the module can fill in.
[[nodiscard]] inline std::expected<format::Template, config::Diagnostic> templ(
    const config::Config& c, std::string_view key, const std::optional<std::string>& format, std::string_view fallback,
    std::initializer_list<std::string_view> fields, bool time) {
  auto t = format::Template::parse(format.value_or(std::string{fallback}));
  if (!t) return std::unexpected{error_at(c, key, "format: " + t.error())};
  for (const auto& p : t->pieces()) {
    const auto* f = std::get_if<format::Field>(&p);
    if (!f) continue;
    if (f->time && time) continue;
    if (f->time || std::ranges::find(fields, f->name) == fields.end())
      return std::unexpected{error_at(c, key, "format: {" + (f->time ? ":" + *f->time : f->name) + "} is not available here")};
  }
  return std::move(*t);
}

}  // namespace detail

// Builds the modules named in the config. Kinds this build does not draw yet are skipped
// with one warning each.
[[nodiscard]] inline std::expected<Bar, config::Diagnostic> build(const config::Config& c,
                                                                  std::vector<config::Diagnostic>& warnings) {
  Bar bar;
  bar.settings = c.bar;
  const auto add = [&](auto& self, const std::string& key, int depth) -> std::expected<std::optional<std::size_t>, config::Diagnostic> {
    const Name name = split_name(key);
    if (name.kind == "niri/workspaces") {
      auto cfg = detail::section<WorkspacesConfig>(c, key, warnings);
      if (!cfg) return std::unexpected{cfg.error()};
      if (cfg->on_click && *cfg->on_click != "activate")
        warnings.push_back(detail::error_at(c, key, "on-click: a workspace click focuses it; other commands are ignored"));
      auto t = detail::templ(c, key, cfg->format, "{value}", {"", "value", "name", "index", "output", "icon"}, false);
      if (!t) return std::unexpected{t.error()};
      bar.modules.push_back(Workspaces{name, std::move(*cfg), std::move(*t)});
      return bar.modules.size() - 1;
    }
    if (name.kind == "niri/window") {
      auto cfg = detail::section<WindowConfig>(c, key, warnings);
      if (!cfg) return std::unexpected{cfg.error()};
      if (const auto* r = cfg->rewrite.object(); r && !r->empty())
        warnings.push_back(detail::error_at(c, key, "rewrite: regex rules are not supported; titles are shown as they are"));
      auto t = detail::templ(c, key, cfg->format, "{title}", {"", "title", "app_id", "col", "max_col"}, false);
      if (!t) return std::unexpected{t.error()};
      bar.modules.push_back(WindowTitle{name, std::move(*cfg), std::move(*t)});
      return bar.modules.size() - 1;
    }
    if (name.kind == "niri/language") {
      auto cfg = detail::section<LanguageConfig>(c, key, warnings);
      if (!cfg) return std::unexpected{cfg.error()};
      auto t = detail::templ(c, key, cfg->format, "{}", {"", "long", "short", "shortDescription", "variant"}, false);
      if (!t) return std::unexpected{t.error()};
      bar.modules.push_back(Language{name, std::move(*cfg), std::move(*t)});
      return bar.modules.size() - 1;
    }
    if (name.kind == "clock") {
      auto cfg = detail::section<ClockConfig>(c, key, warnings);
      if (!cfg) return std::unexpected{cfg.error()};
      auto t = detail::templ(c, key, cfg->format, "{:%H:%M}", {}, true);
      if (!t) return std::unexpected{t.error()};
      bool seconds = false;
      for (const auto& p : t->pieces())
        if (const auto* f = std::get_if<format::Field>(&p); f && f->time) seconds = seconds || shows_seconds(*f->time);
      bar.modules.push_back(Clock{name, std::move(*cfg), std::move(*t), seconds, {}});
      return bar.modules.size() - 1;
    }
    if (name.kind == "custom") {
      auto cfg = detail::section<CustomConfig>(c, key, warnings);
      if (!cfg) return std::unexpected{cfg.error()};
      if (cfg->interval && *cfg->interval <= 0) return std::unexpected{detail::error_at(c, key, "interval: expected 1 or more seconds")};
      if (cfg->signal && (*cfg->signal < 1 || *cfg->signal > 30)) return std::unexpected{detail::error_at(c, key, "signal: expected 1 to 30")};
      auto t = detail::templ(c, key, cfg->format, "{}", {"", "text", "icon", "alt", "percentage"}, false);
      if (!t) return std::unexpected{t.error()};
      Custom m;
      m.name = name, m.cfg = std::move(*cfg), m.fmt = std::move(*t);
      if (!m.cfg.exec) warnings.push_back(detail::error_at(c, key, "no \"exec\": the module shows nothing"));
      bar.modules.push_back(std::move(m));
      return bar.modules.size() - 1;
    }
    if (name.kind == "group") {
      if (depth > 2) return std::unexpected{detail::error_at(c, key, "groups nest at most two deep")};
      auto cfg = detail::section<GroupConfig>(c, key, warnings);
      if (!cfg) return std::unexpected{cfg.error()};
      Group g{name, *cfg, {}};
      for (const auto& member : cfg->modules) {
        auto i = self(self, member, depth + 1);
        if (!i) return std::unexpected{i.error()};
        if (*i) g.members.push_back(**i);
      }
      bar.modules.push_back(std::move(g));
      return bar.modules.size() - 1;
    }
    const json::Value* v = c.section(key);
    warnings.push_back({v ? v->line : 1, v ? v->column : 1, "\"" + key + "\" is not drawn by this build yet"});
    return std::optional<std::size_t>{};
  };
  for (const auto& [list, out] : {std::pair{&c.bar.modules_left, &bar.left}, std::pair{&c.bar.modules_center, &bar.center},
                                  std::pair{&c.bar.modules_right, &bar.right}}) {
    for (const auto& key : *list) {
      auto i = add(add, key, 0);
      if (!i) return std::unexpected{i.error()};
      if (*i) out->push_back(**i);
    }
  }
  return bar;
}

// strftime on local time; an expansion past 255 bytes shows as nothing.
[[nodiscard]] inline std::string strftime_local(const std::string& spec, std::time_t now) {
  std::tm tm{};
  if (!::localtime_r(&now, &tm)) return {};
  char buf[256];
  const auto n = std::strftime(buf, sizeof buf, spec.c_str(), &tm);
  return std::string{buf, n};
}

inline void update_clock(Clock& c, std::time_t now) {
  c.text = c.fmt.render([](std::string_view) { return format::Arg{std::string{}}; },
                        [&](const std::string& spec) { return strftime_local(spec, now); });
}

// The script's output through the module's format, as Waybar fills {}, {text}, {icon}, {alt}
// and {percentage}. Hidden (empty) when the last run failed or printed nothing.
[[nodiscard]] inline std::string custom_text(const Custom& m) {
  if (m.failed || !m.output || m.output->text.empty()) return {};
  const auto& o = *m.output;
  std::vector<std::string> alts;
  if (!o.alt.empty()) alts.push_back(o.alt);
  const auto ic = icon(m.cfg.format_icons, o.percentage, alts);
  return markup_to_text(m.fmt.render(
      [&](std::string_view f) -> format::Arg {
        if (f.empty() || f == "text") return o.text;
        if (f == "icon") return ic;
        if (f == "alt") return o.alt;
        return *json::Number::make(o.percentage, 0);
      },
      [](const std::string&) { return std::string{}; }));
}

// GTK's min-length is a width in characters; for the bar's monospace font, centring the
// text in that many code points draws the same.
[[nodiscard]] constexpr std::string fit(std::string text, const LabelKeys& k) {
  if (text.empty()) return text;
  text = limit(std::move(text), k.max_length);
  const auto len = format::code_points(text);
  if (k.min_length && std::size_t(*k.min_length) > len) {
    const std::size_t gap = std::size_t(*k.min_length) - len;
    text = std::string(gap / 2, ' ') + text + std::string(gap - gap / 2, ' ');
  }
  return text;
}

// The command a button or scroll runs on a module's label keys; nullopt when the key is
// unset or empty (Waybar's "on-click-right": "" disables it).
[[nodiscard]] constexpr std::optional<std::string> command_for(const LabelKeys& k, wl::Input in) {
  const std::optional<std::string>* key = nullptr;
  switch (in) {
    case wl::Input::left: key = &k.on_click; break;
    case wl::Input::middle: key = &k.on_click_middle; break;
    case wl::Input::right: key = &k.on_click_right; break;
    case wl::Input::back: key = &k.on_click_backward; break;
    case wl::Input::forward: key = &k.on_click_forward; break;
    case wl::Input::scroll_up: key = &k.on_scroll_up; break;
    case wl::Input::scroll_down: key = &k.on_scroll_down; break;
    case wl::Input::scroll_left: key = &k.on_scroll_left; break;
    case wl::Input::scroll_right: key = &k.on_scroll_right; break;
  }
  if (!key || !*key || (*key)->empty()) return std::nullopt;
  return **key;
}

// What the bar does for input on module i: the command to launch, and whether a custom
// module's exec runs again (Waybar's exec-on-event).
struct Response {
  std::optional<std::string> command;
  bool rerun = false;
};

[[nodiscard]] inline Response respond(const Bar& bar, std::size_t i, wl::Input in) {
  return std::visit(
      [&](const auto& m) -> Response {
        using T = std::decay_t<decltype(m)>;
        if constexpr (std::is_same_v<T, Group>) {
          return {};
        } else if constexpr (std::is_same_v<T, Workspaces>) {
          return {};  // a button click focuses its workspace; see the widget's workspace
        } else {
          Response r{command_for(m.cfg, in), false};
          if constexpr (std::is_same_v<T, Custom>) r.rerun = r.command.has_value() && m.cfg.exec_on_event;
          return r;
        }
      },
      bar.modules[i]);
}

// The widget tree for the bar on `output` (niri's name for it, e.g. "eDP-1"):
// window#niri-bar.<position> > box#modules-{left,center,right} > modules. Workspace buttons
// carry the workspace a click focuses; niri/window adds Waybar's empty / solo to the window.
[[nodiscard]] inline layout::Widget tree(const Bar& bar, std::string_view output) {
  std::vector<std::string> window_classes;
  const auto widget = [&](auto& self, std::size_t i) -> layout::Widget {
    return std::visit(
        [&](const auto& m) -> layout::Widget {
          using T = std::decay_t<decltype(m)>;
          layout::Widget w;
          w.id = m.name.id;
          w.module = i;
          if (!m.name.css_class.empty()) w.classes.push_back(m.name.css_class);
          if constexpr (std::is_same_v<T, Group>) {
            w.element = "box";
            for (const auto member : m.members) w.children.push_back(self(self, member));
          } else if constexpr (std::is_same_v<T, Clock>) {
            w.element = "label";
            w.text = fit(m.text, m.cfg);
          } else if constexpr (std::is_same_v<T, Workspaces>) {
            w.element = "box";
            for (auto& b : workspace_buttons(bar.niri, m.cfg, m.fmt, output)) {
              layout::Widget label;
              label.element = "label", label.text = std::move(b.text);
              layout::Widget button;
              button.element = "button", button.id = std::move(b.css_id), button.classes = std::move(b.classes);
              button.module = i;
              if (!m.cfg.disable_click) button.workspace = b.id;
              button.children.push_back(std::move(label));
              w.children.push_back(std::move(button));
            }
          } else if constexpr (std::is_same_v<T, WindowTitle>) {
            auto v = window_view(bar.niri, m.cfg, m.fmt, output);
            w.element = "label";
            w.text = fit(std::move(v.text), m.cfg);
            for (auto& cls : v.bar_classes) window_classes.push_back(std::move(cls));
          } else if constexpr (std::is_same_v<T, Language>) {
            w.element = "label";
            w.text = fit(language_text(bar.niri, bar.xkb, m.fmt), m.cfg);
          } else {
            w.element = "label";
            w.text = fit(custom_text(m), m.cfg);
            if (m.output)
              for (const auto& cls : m.output->classes) w.classes.push_back(cls);
          }
          return w;
        },
        bar.modules[i]);
  };
  layout::Widget root;
  root.element = "window", root.id = "niri-bar";
  root.classes.push_back(bar.settings.position == config::Position::top ? "top" : "bottom");
  for (const auto& [id, list] : {std::pair{"modules-left", &bar.left}, std::pair{"modules-center", &bar.center},
                                 std::pair{"modules-right", &bar.right}}) {
    layout::Widget section;
    section.element = "box", section.id = id;
    for (const auto i : *list) section.children.push_back(widget(widget, i));
    root.children.push_back(std::move(section));
  }
  for (auto& cls : window_classes) root.classes.push_back(std::move(cls));
  return root;
}

}  // namespace nbar::modules
