#pragma once

#include <sys/types.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <expected>
#include <initializer_list>
#include <span>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "config/bar.hpp"
#include "config/map.hpp"
#include "fd.hpp"
#include "wall_clock.hpp"
#include "format.hpp"
#include "layout.hpp"
#include "modules/modules.hpp"
#include "process.hpp"
#include "wl/client.hpp"
#include "modules/niri.hpp"
#include "modules/power.hpp"
#include "modules/system.hpp"
#include "modules/calendar.hpp"
#include "modules/clock.hpp"
#include "modules/network.hpp"
#include "modules/pulseaudio.hpp"
#include "pulse/client.hpp"
#include "net/live.hpp"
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
  std::optional<format::Template> tooltip_fmt;  // tooltip-format, when set
  CalendarOptions calendar;
  CalendarView view;          // changed by the clock's actions
  std::int32_t on_scroll = 1;  // months per shift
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

struct BatteryConfig : LabelKeys {
  std::optional<std::string> bat, adapter;
  bool design_capacity = false;
  std::optional<std::int32_t> full_at;
  bool full_at_plugged = false;
  std::optional<std::int32_t> interval;  // seconds between rereads; uevents also reread at once
  json::Value states, events;
  std::optional<std::string> format_time, format_eta;
};

struct Battery {
  Name name;
  BatteryConfig cfg;
  json::Value section;  // the raw section, for the format-<status>-<state> keys
  format::Template time_fmt, eta_fmt;
  std::optional<std::string> dir, adapter;  // /sys/class/power_supply/<name>
  BatteryInfo info;
  std::string state, last_event;
  std::time_t next_read = 0;
};

struct BacklightConfig : LabelKeys {
  std::optional<std::string> device;
  std::optional<std::int32_t> interval;
  json::Value states;
};

struct Backlight {
  Name name;
  BacklightConfig cfg;
  json::Value section;
  std::optional<BacklightDevice> device;
  std::time_t next_read = 0;
};

struct Cpu {
  Name name;
  CpuConfig cfg;
  json::Value section;
  std::vector<sys::CpuTimes> last;  // the previous /proc/stat reading
  CpuReading reading;
  CpuSources sources;
  std::time_t next_read = 0;
};

struct Memory {
  Name name;
  MemoryConfig cfg;
  json::Value section;
  sys::Meminfo info;
  std::time_t next_read = 0;
};

struct Thermometer {
  Name name;
  TemperatureConfig cfg;
  json::Value section;
  std::optional<std::string> path;  // resolved at startup
  std::optional<sys::Temperature> reading;
  std::time_t next_read = 0;
};

struct Network {
  Name name;
  NetworkConfig cfg;
  json::Value section;
  std::unique_ptr<net::Live> live;  // the sockets; a pointer so the module stays movable
  std::time_t next_read = 0;
};

struct Pulseaudio {
  Name name;
  PulseaudioConfig cfg;
  json::Value section;
  Fd sock;  // invalid while disconnected; the loop retries at next_retry
  pulse::Client client;
  std::uint64_t shown = 0;  // the client revision last drawn
  std::time_t next_retry = 0;
};

using Module = std::variant<Clock, Custom, Group, Workspaces, WindowTitle, Language, Battery, Backlight, Cpu, Memory,
                            Thermometer, Network, Pulseaudio>;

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

// Like section(), for modules whose formats are keyed by state: format-<x> and
// tooltip-format-<x> keys (other than format-icons and format-time) are taken as such and
// not reported as unknown.
template <class T>
[[nodiscard]] constexpr std::expected<T, config::Diagnostic> section_with_state_formats(const config::Config& c,
                                                                               std::string_view key,
                                                                               std::vector<config::Diagnostic>& warnings) {
  const json::Value* v = c.section(key);
  json::Value::Object kept;
  if (v && v->object())
    for (const auto& m : *v->object())
      if (!(m.key.starts_with("format-") || m.key.starts_with("tooltip-format-")) || m.key == "format-icons" ||
          m.key == "format-time" || m.key == "format-eta" || m.key == "format-source" || m.key == "format-source-muted")
        kept.push_back(m);
  const json::Value filtered{std::move(kept), v ? v->line : 1, v ? v->column : 1};
  return config::read<T>(filtered, key, warnings);
}

[[nodiscard]] constexpr config::Diagnostic error_at(const config::Config& c, std::string_view key, std::string message) {
  const json::Value* v = c.section(key);
  return {v ? v->line : 1, v ? v->column : 1, std::string{key} + ": " + std::move(message)};
}

// The template, with every field checked against what the module can fill in.
[[nodiscard]] constexpr std::expected<format::Template, config::Diagnostic> templ(
    const config::Config& c, std::string_view key, const std::optional<std::string>& format, std::string_view fallback,
    std::span<const std::string_view> fields, bool time, bool (*also)(std::string_view) = nullptr) {
  auto t = format::Template::parse(format.value_or(std::string{fallback}));
  if (!t) return std::unexpected{error_at(c, key, "format: " + t.error())};
  for (const auto& p : t->pieces()) {
    const auto* f = std::get_if<format::Field>(&p);
    if (!f) continue;
    if (f->time && time) continue;
    if (f->time || (std::ranges::find(fields, f->name) == fields.end() && !(also && also(f->name))))
      return std::unexpected{error_at(c, key, "format: {" + (f->time ? ":" + *f->time : f->name) + "} is not available here")};
  }
  return std::move(*t);
}

[[nodiscard]] constexpr std::expected<format::Template, config::Diagnostic> templ(
    const config::Config& c, std::string_view key, const std::optional<std::string>& format, std::string_view fallback,
    std::initializer_list<std::string_view> fields, bool time) {
  return templ(c, key, format, fallback, std::span{fields.begin(), fields.size()}, time);
}

// Every string format and format-<x> of a section must parse and use only the given fields,
// so a typo in format-charging fails at startup, not when the battery starts charging.
[[nodiscard]] constexpr std::optional<config::Diagnostic> check_formats(const config::Config& c, std::string_view key,
                                                                     std::span<const std::string_view> fields,
                                                                     bool (*also)(std::string_view) = nullptr) {
  const json::Value* v = c.section(key);
  if (!v || !v->object()) return std::nullopt;
  for (const auto& m : *v->object()) {
    const bool is_format = m.key == "format" || m.key.starts_with("format-") || m.key == "tooltip-format" ||
                           m.key.starts_with("tooltip-format-");
    if (!is_format || m.key == "format-icons" || m.key == "format-time" || m.key == "format-eta" ||
        m.key.starts_with("format-source") || !m.value.string())
      continue;
    auto t = templ(c, key, *m.value.string(), "", fields, false, also);
    if (!t) return config::Diagnostic{m.value.line, m.value.column, m.key + ": " + t.error().message};
  }
  return std::nullopt;
}

[[nodiscard]] constexpr std::optional<config::Diagnostic> check_formats(const config::Config& c, std::string_view key,
                                                                     std::initializer_list<std::string_view> fields) {
  return check_formats(c, key, std::span{fields.begin(), fields.size()});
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
    if (name.kind == "battery") {
      auto cfg = detail::section_with_state_formats<BatteryConfig>(c, key, warnings);
      if (!cfg) return std::unexpected{cfg.error()};
      if (auto e = detail::check_formats(c, key, battery_fields))
        return std::unexpected{*e};
      auto time_fmt = detail::templ(c, key, cfg->format_time, "{H} h {M} min", {"H", "M", "m"}, false);
      if (!time_fmt) return std::unexpected{time_fmt.error()};
      if (cfg->interval && *cfg->interval <= 0) return std::unexpected{detail::error_at(c, key, "interval: expected 1 or more seconds")};
      auto eta_fmt = detail::templ(c, key, cfg->format_eta, "{:%H:%M}", std::initializer_list<std::string_view>{}, true);
      if (!eta_fmt) return std::unexpected{eta_fmt.error()};
      Battery b;
      b.name = name, b.cfg = std::move(*cfg), b.time_fmt = std::move(*time_fmt), b.eta_fmt = std::move(*eta_fmt);
      if (const auto* v = c.section(key)) b.section = *v;
      bar.modules.push_back(std::move(b));
      return bar.modules.size() - 1;
    }
    if (name.kind == "backlight") {
      auto cfg = detail::section_with_state_formats<BacklightConfig>(c, key, warnings);
      if (!cfg) return std::unexpected{cfg.error()};
      if (auto e = detail::check_formats(c, key, {"", "percent", "icon"})) return std::unexpected{*e};
      Backlight b;
      b.name = name, b.cfg = std::move(*cfg);
      if (const auto* v = c.section(key)) b.section = *v;
      bar.modules.push_back(std::move(b));
      return bar.modules.size() - 1;
    }
    if (name.kind == "cpu" || name.kind == "memory" || name.kind == "temperature") {
      const auto interval_ok = [&](const std::optional<std::int32_t>& i) -> std::optional<config::Diagnostic> {
        if (i && *i <= 0) return detail::error_at(c, key, "interval: expected 1 or more seconds");
        return std::nullopt;
      };
      const json::Value* raw = c.section(key);
      if (name.kind == "cpu") {
        auto cfg = detail::section_with_state_formats<CpuConfig>(c, key, warnings);
        if (!cfg) return std::unexpected{cfg.error()};
        if (auto e = detail::check_formats(c, key, cpu_fields, is_core_field)) return std::unexpected{*e};
        if (auto e = interval_ok(cfg->interval)) return std::unexpected{*e};
        Cpu m;
        m.name = name, m.cfg = std::move(*cfg);
        if (raw) m.section = *raw, m.sources = cpu_sources(*raw);
        bar.modules.push_back(std::move(m));
      } else if (name.kind == "memory") {
        auto cfg = detail::section_with_state_formats<MemoryConfig>(c, key, warnings);
        if (!cfg) return std::unexpected{cfg.error()};
        if (auto e = detail::check_formats(c, key, memory_fields)) return std::unexpected{*e};
        if (auto e = interval_ok(cfg->interval)) return std::unexpected{*e};
        if (cfg->unit && !sys::unit_named(*cfg->unit))
          return std::unexpected{detail::error_at(c, key, "unit: expected B, kB, kiB, MB, MiB, GB, GiB, TB or TiB")};
        Memory m;
        m.name = name, m.cfg = std::move(*cfg);
        if (raw) m.section = *raw;
        bar.modules.push_back(std::move(m));
      } else {
        auto cfg = detail::section_with_state_formats<TemperatureConfig>(c, key, warnings);
        if (!cfg) return std::unexpected{cfg.error()};
        if (auto e = detail::check_formats(c, key, temperature_fields)) return std::unexpected{*e};
        if (auto e = interval_ok(cfg->interval)) return std::unexpected{*e};
        Thermometer m;
        m.name = name, m.cfg = std::move(*cfg);
        if (raw) m.section = *raw;
        bar.modules.push_back(std::move(m));
      }
      return bar.modules.size() - 1;
    }
    if (name.kind == "pulseaudio") {
      auto cfg = detail::section_with_state_formats<PulseaudioConfig>(c, key, warnings);
      if (!cfg) return std::unexpected{cfg.error()};
      if (auto e = detail::check_formats(c, key, pulseaudio_fields)) return std::unexpected{*e};
      for (const auto* f : {&cfg->format_source, &cfg->format_source_muted})
        if (auto t = detail::templ(c, key, *f, "{volume}%", std::span{source_fields}, false); !t) return std::unexpected{t.error()};
      if (cfg->scroll_step && (*cfg->scroll_step < 1 || *cfg->scroll_step > 100))
        return std::unexpected{detail::error_at(c, key, "scroll-step: expected 1 to 100")};
      if (cfg->max_volume && (*cfg->max_volume < 1 || *cfg->max_volume > 1000))
        return std::unexpected{detail::error_at(c, key, "max-volume: expected 1 to 1000")};
      Pulseaudio m;
      m.name = name, m.cfg = std::move(*cfg);
      if (const auto* raw = c.section(key)) m.section = *raw;
      bar.modules.push_back(std::move(m));
      return bar.modules.size() - 1;
    }
    if (name.kind == "network") {
      auto cfg = detail::section_with_state_formats<NetworkConfig>(c, key, warnings);
      if (!cfg) return std::unexpected{cfg.error()};
      if (auto e = detail::check_formats(c, key, network_fields)) return std::unexpected{*e};
      if (cfg->interval && *cfg->interval <= 0) return std::unexpected{detail::error_at(c, key, "interval: expected 1 or more seconds")};
      Network m;
      m.name = name, m.cfg = std::move(*cfg);
      if (const auto* raw = c.section(key)) m.section = *raw;
      m.live = std::make_unique<net::Live>(m.cfg.interface);
      bar.modules.push_back(std::move(m));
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
      Clock m;
      m.name = name, m.fmt = std::move(*t), m.seconds = seconds;
      if (const auto* tf = cfg->tooltip_format.string()) {
        auto tt = detail::templ(c, key, *tf, "", std::initializer_list<std::string_view>{"calendar"}, true);
        if (!tt) return std::unexpected{tt.error()};
        m.tooltip_fmt = std::move(*tt);
      }
      if (cfg->calendar.object()) {
        auto cal = config::read<CalendarConfig>(cfg->calendar, std::string{key} + ".calendar", warnings);
        if (!cal) return std::unexpected{cal.error()};
        auto opts = calendar_options(*cal);
        if (!opts) return std::unexpected{detail::error_at(c, key, opts.error())};
        m.calendar = *opts, m.view.mode = opts->mode, m.on_scroll = cal->on_scroll.value_or(1);
        // calendar.on-click-right is Waybar's old spelling of actions.on-click-right.
        if (cal->on_click_right && !cfg->actions.find("on-click-right")) {
          json::Value::Object a = cfg->actions.object() ? *cfg->actions.object() : json::Value::Object{};
          a.push_back({"on-click-right", json::Value{*cal->on_click_right}});
          cfg->actions = json::Value{std::move(a)};
        }
      }
      if (const auto* a = cfg->actions.object())
        for (const auto& [input, action] : *a)
          if (!action.string() || (*action.string() != "mode" && !action.string()->starts_with("shift_")))
            warnings.push_back(detail::error_at(c, key, "actions." + input + ": only mode and shift_* actions are supported"));
      m.cfg = std::move(*cfg);
      bar.modules.push_back(std::move(m));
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
  return (m.fmt.render(
      [&](std::string_view f) -> format::Arg {
        if (f.empty() || f == "text") return o.text;
        if (f == "icon") return ic;
        if (f == "alt") return o.alt;
        return *json::Number::make(o.percentage, 0);
      },
      [](const std::string&) { return std::string{}; }));
}

// Waybar's {timeTo}: "Empty in <time>" discharging, "Full in <time>" charging, else the status.
[[nodiscard]] inline std::string time_to_text(const BatteryInfo& i, const format::Template& time_fmt) {
  const auto t = time_text(i.seconds, time_fmt);
  if (i.seconds > 0 && i.status == "Discharging") return "Empty in " + t;
  if (i.seconds > 0 && i.status == "Charging") return "Full in " + t;
  return i.status;
}

// Waybar's {eta}: the clock time the battery empties or fills; empty under a minute.
[[nodiscard]] inline std::string eta_text(std::int64_t seconds, const format::Template& eta_fmt, std::time_t now) {
  if (seconds < 60) return {};
  return eta_fmt.render([](std::string_view) { return format::Arg{std::string{}}; },
                        [&](const std::string& spec) { return strftime_local(spec, now + seconds); });
}

// The battery's label: the format its status and state select, Waybar's fields. Empty (the
// module hidden) without a battery, or when the selected format is empty.
[[nodiscard]] inline std::string battery_text(const Battery& b, bool tooltip = false) {
  if (!b.dir) return {};
  const auto status = status_class(b.info.status);
  const auto text = tooltip ? pick_format(b.section, status, b.state, tooltip_base(b.section, "{timeTo}"), "tooltip-format")
                            : pick_format(b.section, status, b.state, b.cfg.format.value_or("{capacity}%"));
  auto t = format::Template::parse(text);
  if (!t || text.empty()) return {};  // every format was checked at load; empty hides, as in Waybar
  std::vector<std::string> alts{status + "-" + b.state, status, b.state};
  const auto ic = icon(b.cfg.format_icons, b.info.capacity, alts);
  return (t->render(
      [&](std::string_view f) -> format::Arg {
        if (f == "icon") return ic;
        if (f == "power") return *json::Number::make(b.info.power_uw, -6);
        if (f == "time") return time_text(b.info.seconds, b.time_fmt);
        if (f == "cycles") return *json::Number::make(b.info.cycles, 0);
        if (f == "timeTo") return time_to_text(b.info, b.time_fmt);
        if (f == "eta") return eta_text(b.info.seconds, b.eta_fmt, wall_seconds());
        if (f == "health") return b.info.health_tenths ? format::Arg{*json::Number::make(*b.info.health_tenths, -1)} : format::Arg{std::string{}};
        return *json::Number::make(b.info.capacity, 0);  // {} and {capacity}
      },
      [](const std::string&) { return std::string{}; }));
}

[[nodiscard]] inline std::string backlight_text(const Backlight& b, bool tooltip = false) {
  if (!b.device) return {};
  const auto percent = backlight_percent(*b.device);
  const auto state = state_of(b.cfg.states, percent, false);
  const auto label_format = pick_format(b.section, state, "", b.cfg.format.value_or("{percent}%"));  // format-<state>
  // Waybar's tooltip: tooltip-format, else the label's format.
  const auto chosen = tooltip ? tooltip_base(b.section, label_format) : label_format;
  auto t = format::Template::parse(chosen);
  if (!t || chosen.empty()) return {};
  const auto ic = icon(b.cfg.format_icons, percent, {});
  return (t->render(
      [&](std::string_view f) -> format::Arg {
        if (f == "icon") return ic;
        return *json::Number::make(percent, 0);  // {} and {percent}
      },
      [](const std::string&) { return std::string{}; }));
}

// A label from markup: its runs (or, for markup that does not parse, its tags dropped), cut
// to max-length and padded to min-length. GTK's min-length is a width in characters; for the
// bar's monospace font, centring the text in that many code points draws the same. A bar
// label is one line: newlines become spaces.
struct Label {
  std::string text;
  std::vector<markup::Run> runs;
};

[[nodiscard]] constexpr Label fit(std::string_view m, const LabelKeys& k) {
  auto runs = markup::runs_or_plain(m, markup_to_text(m));
  for (auto& r : runs)
    for (auto& c : r.text)
      if (c == '\n') c = ' ';
  runs = limit_runs(std::move(runs), k.max_length);
  std::size_t len = 0;
  for (const auto& r : runs) len += format::code_points(r.text);
  if (len == 0) return {};
  if (k.min_length && std::size_t(*k.min_length) > len) {
    const std::size_t gap = std::size_t(*k.min_length) - len;
    runs.insert(runs.begin(), markup::Run{std::string(gap / 2, ' '), {}});
    runs.push_back({std::string(gap - gap / 2, ' '), {}});
  }
  return {markup::plain(runs), std::move(runs)};
}

constexpr void set_label(layout::Widget& w, std::string_view m, const LabelKeys& k) {
  auto l = fit(m, k);
  w.text = std::move(l.text);
  w.runs = std::move(l.runs);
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
  std::int32_t volume_step = 0;  // pulseaudio's own scroll: percent up (+) or down (-)
  std::string clock_action;      // the clock's own action: mode, shift_up, ...
};

[[nodiscard]] inline Response respond(const Bar& bar, std::size_t i, wl::Input in) {
  return std::visit(
      [&](const auto& m) -> Response {
        using T = std::decay_t<decltype(m)>;
        if constexpr (std::is_same_v<T, Group>) {
          return {};
        } else if constexpr (std::is_same_v<T, Workspaces>) {
          return {};  // a button click focuses its workspace; see the widget's workspace
        } else if constexpr (std::is_same_v<T, Clock>) {
          // A configured action takes the input; else the module's own command, if any.
          constexpr std::pair<wl::Input, std::string_view> keys[] = {
              {wl::Input::left, "on-click"},           {wl::Input::middle, "on-click-middle"},
              {wl::Input::right, "on-click-right"},    {wl::Input::back, "on-click-backward"},
              {wl::Input::forward, "on-click-forward"}, {wl::Input::scroll_up, "on-scroll-up"},
              {wl::Input::scroll_down, "on-scroll-down"}, {wl::Input::scroll_left, "on-scroll-left"},
              {wl::Input::scroll_right, "on-scroll-right"}};
          for (const auto& [k, name] : keys)
            if (k == in)
              if (const auto* a = m.cfg.actions.find(name); a && a->string()) return Response{std::nullopt, false, 0, *a->string()};
          return Response{command_for(m.cfg, in), false, 0, {}};
        } else if constexpr (std::is_same_v<T, Pulseaudio>) {
          // Waybar changes the volume itself only when neither scroll command is set.
          Response r{command_for(m.cfg, in), false, 0, {}};
          const bool scroll = in == wl::Input::scroll_up || in == wl::Input::scroll_down ||
                              in == wl::Input::scroll_left || in == wl::Input::scroll_right;
          if (scroll && !m.cfg.on_scroll_up && !m.cfg.on_scroll_down) {
            const auto step = m.cfg.scroll_step.value_or(1);
            r.volume_step = in == wl::Input::scroll_up || in == wl::Input::scroll_right ? step : -step;
          }
          return r;
        } else {
          Response r{command_for(m.cfg, in), false, 0, {}};
          if constexpr (std::is_same_v<T, Custom>) r.rerun = r.command.has_value() && m.cfg.exec_on_event;
          return r;
        }
      },
      bar.modules[i]);
}

// The markup a module's tooltip shows, as Waybar fills it; empty: no tooltip.
[[nodiscard]] inline std::string tooltip_text(const Bar& bar, std::size_t i, std::string_view output, std::time_t now) {
  return std::visit(
      [&](const auto& m) -> std::string {
        using T = std::decay_t<decltype(m)>;
        if constexpr (std::is_same_v<T, Group> || std::is_same_v<T, Workspaces>) {
          return {};
        } else {
          if (!tooltip_enabled(m.cfg.tooltip)) return {};
          if constexpr (std::is_same_v<T, Clock>) {
            if (!m.tooltip_fmt) return {};
            std::tm tm{};
            if (!::localtime_r(&now, &tm)) return {};
            const Date today{tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday};
            return (clock_tooltip(*m.tooltip_fmt, m.calendar, m.view, today,
                                                [&](const std::string& spec) { return strftime_local(spec, now); }));
          } else if constexpr (std::is_same_v<T, Custom>) {
            if (m.failed || !m.output) return {};
            const auto& o = *m.output;
            if (const auto* tf = m.cfg.tooltip_format.string()) {
              const auto t = format::Template::parse(*tf);
              if (!t) return {};
              std::vector<std::string> alts;
              if (!o.alt.empty()) alts.push_back(o.alt);
              return (t->render(
                  [&](std::string_view f) -> format::Arg {
                    if (f == "tooltip") return o.tooltip;
                    if (f == "alt") return o.alt;
                    if (f == "icon") return icon(m.cfg.format_icons, o.percentage, alts);
                    if (f == "percentage") return *json::Number::make(o.percentage, 0);
                    return o.text;
                  },
                  [](const std::string&) { return std::string{}; }));
            }
            return o.text == o.tooltip ? custom_text(m) : o.tooltip;
          } else if constexpr (std::is_same_v<T, WindowTitle>) {
            const auto* ws = [&]() -> const niri::Workspace* {
              for (const auto& w : bar.niri.workspaces)
                if (m.cfg.separate_outputs ? w.active && w.output == output : w.focused) return &w;
              return nullptr;
            }();
            const auto* win = ws && ws->active_window ? bar.niri.window(*ws->active_window) : nullptr;
            return win ? markup::escape(win->title) : std::string{};
          } else if constexpr (std::is_same_v<T, Language>) {
            return {};
          } else if constexpr (std::is_same_v<T, Battery>) {
            return battery_text(m, true);
          } else if constexpr (std::is_same_v<T, Backlight>) {
            return backlight_text(m, true);
          } else if constexpr (std::is_same_v<T, Cpu>) {
            return m.last.empty() ? std::string{} : cpu_text(m.reading, m.cfg, m.section, true);
          } else if constexpr (std::is_same_v<T, Memory>) {
            return memory_text(m.info, m.cfg, m.section, true);
          } else if constexpr (std::is_same_v<T, Thermometer>) {
            return m.reading ? temperature_text(*m.reading, m.cfg, m.section, true) : std::string{};
          } else if constexpr (std::is_same_v<T, Network>) {
            const auto& st = m.live->client.state();
            return network_text(st, m.live->traffic, m.live->link_speed, m.cfg, m.section, true);
          } else if constexpr (std::is_same_v<T, Pulseaudio>) {
            return m.sock ? pulseaudio_text(m.client, m.cfg, m.section, true) : std::string{};
          }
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
            set_label(w, m.text, m.cfg);
          } else if constexpr (std::is_same_v<T, Workspaces>) {
            w.element = "box";
            for (auto& b : workspace_buttons(bar.niri, m.cfg, m.fmt, output)) {
              layout::Widget label;
              label.element = "label";
              set_label(label, b.text, LabelKeys{});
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
            set_label(w, std::move(v.text), m.cfg);
            for (auto& cls : v.bar_classes) window_classes.push_back(std::move(cls));
          } else if constexpr (std::is_same_v<T, Language>) {
            w.element = "label";
            set_label(w, language_text(bar.niri, bar.xkb, m.fmt), m.cfg);
          } else if constexpr (std::is_same_v<T, Battery>) {
            w.element = "label";
            set_label(w, battery_text(m), m.cfg);
            if (m.dir) {
              w.classes.push_back(status_class(m.info.status));
              if (!m.state.empty()) w.classes.push_back(m.state), window_classes.push_back("battery-" + m.state);
            }
          } else if constexpr (std::is_same_v<T, Cpu>) {
            w.element = "label";
            set_label(w, m.last.empty() ? std::string{} : cpu_text(m.reading, m.cfg, m.section), m.cfg);
            if (!m.reading.usage.empty())
              if (auto st = state_of(m.cfg.states, m.reading.usage[0], false); !st.empty()) w.classes.push_back(std::move(st));
          } else if constexpr (std::is_same_v<T, Memory>) {
            w.element = "label";
            set_label(w, memory_text(m.info, m.cfg, m.section), m.cfg);
            if (auto st = state_of(m.cfg.states, sys::used_percent(m.info.total, m.info.available), false); !st.empty())
              w.classes.push_back(std::move(st));
          } else if constexpr (std::is_same_v<T, Thermometer>) {
            w.element = "label";
            set_label(w, m.reading ? temperature_text(*m.reading, m.cfg, m.section) : std::string{}, m.cfg);
            if (m.reading)
              if (const auto st = temperature_state(m.reading->c, m.cfg); !st.empty()) w.classes.emplace_back(st);
          } else if constexpr (std::is_same_v<T, Pulseaudio>) {
            w.element = "label";
            set_label(w, m.sock ? pulseaudio_text(m.client, m.cfg, m.section) : std::string{}, m.cfg);
            if (m.sock)
              for (auto& cls : pulseaudio_classes(m.client, m.cfg)) w.classes.push_back(std::move(cls));
          } else if constexpr (std::is_same_v<T, Network>) {
            w.element = "label";
            const auto& st = m.live->client.state();
            set_label(w, network_text(st, m.live->traffic, m.live->link_speed, m.cfg, m.section), m.cfg);
            for (auto& cls : network_classes(st, m.cfg)) w.classes.push_back(std::move(cls));
          } else if constexpr (std::is_same_v<T, Backlight>) {
            w.element = "label";
            set_label(w, backlight_text(m), m.cfg);
            if (m.device)
              if (auto s = state_of(m.cfg.states, backlight_percent(*m.device), false); !s.empty()) w.classes.push_back(std::move(s));
          } else {
            w.element = "label";
            set_label(w, custom_text(m), m.cfg);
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
