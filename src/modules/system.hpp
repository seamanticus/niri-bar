#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "config/json.hpp"
#include "format.hpp"
#include "modules/modules.hpp"
#include "modules/power.hpp"
#include "sys/system.hpp"

// cpu, memory and temperature: their config sections and what they show, as Waybar's
// cpu.cpp, memory/common.cpp and temperature.cpp compute it.
namespace nbar::modules {

struct CpuConfig : LabelKeys {
  std::optional<std::int32_t> interval;
  json::Value states;
};

struct MemoryConfig : LabelKeys {
  std::optional<std::int32_t> interval;
  json::Value states;
  std::optional<std::string> unit;
};

struct TemperatureConfig : LabelKeys {
  std::optional<std::int32_t> interval;
  std::optional<std::int32_t> thermal_zone, critical_threshold, warning_threshold;
  json::Value hwmon_path, hwmon_path_abs;  // a path or a list of paths
  std::optional<std::string> hwmon_name, hwmon_by_name, input_filename;
};

// Format fields: fixed names, plus cpu's usage<N> / icon<N> for core N.
[[nodiscard]] constexpr bool is_core_field(std::string_view f) {
  for (const std::string_view prefix : {"usage", "icon"})
    if (f.size() > prefix.size() && f.starts_with(prefix) &&
        f.substr(prefix.size()).find_first_not_of("0123456789") == std::string_view::npos)
      return true;
  return false;
}
inline constexpr std::array<std::string_view, 11> cpu_fields{"",      "usage",  "load",          "load1",         "load5",        "load15",
                                                             "icon",  "icons",  "max_frequency", "min_frequency", "avg_frequency"};
inline constexpr std::array<std::string_view, 11> memory_fields{"",     "percentage", "icon",    "total",     "swapTotal", "swapPercentage",
                                                                "swapState", "used", "swapUsed", "avail", "swapAvail"};
inline constexpr std::array<std::string_view, 5> temperature_fields{"", "temperatureC", "temperatureF", "temperatureK", "icon"};

// What a cpu reading shows. usage[0] is the total, usage[1..] the cores.
struct CpuReading {
  std::vector<std::int32_t> usage;
  std::array<json::Number, 3> load;
  sys::Frequencies freq;
};

// The files beyond /proc/stat that the section's formats need. /proc/cpuinfo is costly: the
// kernel prints every core's details on each read.
struct CpuSources {
  bool load = false, freq = false;
  friend constexpr bool operator==(CpuSources, CpuSources) = default;
};

[[nodiscard]] constexpr CpuSources cpu_sources(const json::Value& section) {
  CpuSources s;
  const auto* members = section.object();
  if (!members) return s;
  for (const auto& m : *members) {
    const bool is_format = m.key == "format" || m.key == "tooltip-format" ||
                           (m.key.starts_with("format-") && m.key != "format-icons") || m.key.starts_with("tooltip-format-");
    if (!is_format || !m.value.string()) continue;
    const auto t = format::Template::parse(*m.value.string());
    if (!t) return {true, true};  // build() rejects it; reading everything is the safe answer
    for (const auto& p : t->pieces())
      if (const auto* f = std::get_if<format::Field>(&p)) {
        s.load = s.load || f->name.starts_with("load");
        s.freq = s.freq || f->name.ends_with("_frequency");
      }
  }
  return s;
}

// Waybar's default cpu tooltip: the total, then each core.
[[nodiscard]] constexpr std::string cpu_cores_text(const std::vector<std::int32_t>& usage) {
  const auto n = [](std::int64_t v) { return format::plain(*json::Number::make(v, 0)); };
  std::string s;
  for (std::size_t i = 0; i < usage.size(); ++i)
    s += i == 0 ? "Total: " + n(usage[0]) + "%" : "\nCore" + n(static_cast<std::int64_t>(i - 1)) + ": " + n(usage[i]) + "%";
  return s;
}

[[nodiscard]] constexpr std::string cpu_text(const CpuReading& r, const CpuConfig& cfg, const json::Value& section,
                                             bool tooltip = false) {
  const std::int32_t total = r.usage.empty() ? 0 : r.usage[0];
  const auto state = state_of(cfg.states, total, false);
  const std::string base = tooltip ? tooltip_base(section, "") : cfg.format.value_or("{usage}%");
  const auto chosen = pick_format(section, state, "", base, tooltip ? "tooltip-format" : "format");
  if (tooltip && chosen.empty()) return cpu_cores_text(r.usage);
  const auto t = format::Template::parse(chosen);
  if (!t || chosen.empty()) return {};
  const std::vector<std::string> alts{state};
  const auto num = [](std::int64_t v) { return *json::Number::make(v, 0); };
  return (t->render(
      [&](std::string_view f) -> format::Arg {
        if (f == "icon") return icon(cfg.format_icons, total, alts);
        if (f == "icons") {
          std::string all;
          for (std::size_t i = 1; i < r.usage.size(); ++i) all += icon(cfg.format_icons, r.usage[i], alts);
          return all;
        }
        if (f == "load" || f == "load1") return r.load[0];
        if (f == "load5") return r.load[1];
        if (f == "load15") return r.load[2];
        if (f == "max_frequency") return r.freq.max;
        if (f == "min_frequency") return r.freq.min;
        if (f == "avg_frequency") return r.freq.avg;
        if (is_core_field(f)) {
          const bool is_icon = f.starts_with("icon");
          std::size_t core = 0;
          for (const char c : f.substr(is_icon ? 4 : 5)) core = core * 10 + std::size_t(c - '0');
          const std::int32_t u = core + 1 < r.usage.size() ? r.usage[core + 1] : 0;
          return is_icon ? format::Arg{icon(cfg.format_icons, u, alts)} : format::Arg{num(u)};
        }
        return num(total);  // {} and {usage}
      },
      [](const std::string&) { return std::string{}; }));
}

[[nodiscard]] constexpr std::string memory_text(const sys::Meminfo& m, const MemoryConfig& cfg, const json::Value& section,
                                                bool tooltip = false) {
  if (m.total <= 0) return {};
  const auto unit = sys::unit_named(cfg.unit.value_or("GiB")).value_or(sys::Unit{"GiB", 1 << 20, 1});
  const auto percent = sys::used_percent(m.total, m.available);
  const auto state = state_of(cfg.states, percent, false);
  // Waybar's default tooltip: "11.4GiB used".
  const std::string base =
      tooltip ? tooltip_base(section, "{used:.1f}" + std::string{unit.name} + " used") : cfg.format.value_or("{}%");
  const auto chosen = pick_format(section, state, "", base, tooltip ? "tooltip-format" : "format");
  const auto t = format::Template::parse(chosen);
  if (!t || chosen.empty()) return {};
  const std::vector<std::string> alts{state};
  return (t->render(
      [&](std::string_view f) -> format::Arg {
        if (f == "icon") return icon(cfg.format_icons, percent, alts);
        if (f == "total") return sys::in_unit(m.total, unit);
        if (f == "swapTotal") return sys::in_unit(m.swap_total, unit);
        if (f == "swapPercentage") return *json::Number::make(sys::used_percent(m.swap_total, m.swap_free), 0);
        if (f == "swapState") return std::string{m.swap_total == 0 ? "Off" : "On"};
        if (f == "used") return sys::in_unit(m.total - m.available, unit);
        if (f == "swapUsed") return sys::in_unit(m.swap_total - m.swap_free, unit);
        if (f == "avail") return sys::in_unit(m.available, unit);
        if (f == "swapAvail") return sys::in_unit(m.swap_free, unit);
        return *json::Number::make(percent, 0);  // {} and {percentage}
      },
      [](const std::string&) { return std::string{}; }));
}

// critical or warning (critical first), from the thresholds; empty when neither applies.
[[nodiscard]] constexpr std::string_view temperature_state(std::int32_t c, const TemperatureConfig& cfg) {
  if (cfg.critical_threshold && c >= *cfg.critical_threshold) return "critical";
  if (cfg.warning_threshold && c >= *cfg.warning_threshold) return "warning";
  return {};
}

[[nodiscard]] constexpr std::string temperature_text(const sys::Temperature& t, const TemperatureConfig& cfg,
                                                     const json::Value& section, bool tooltip = false) {
  const auto state = temperature_state(t.c, cfg);
  const std::string fallback = tooltip ? tooltip_base(section, "{temperatureC}°C") : cfg.format.value_or("{temperatureC}°C");
  const auto chosen = pick_format(section, state, "", fallback, tooltip ? "tooltip-format" : "format");
  const auto tpl = format::Template::parse(chosen);
  if (!tpl || chosen.empty()) return {};
  const auto num = [](std::int64_t v) { return *json::Number::make(v, 0); };
  return (tpl->render(
      [&](std::string_view f) -> format::Arg {
        if (f == "icon") return icon(cfg.format_icons, t.c, {}, cfg.critical_threshold.value_or(0));
        if (f == "temperatureF") return num(t.f);
        if (f == "temperatureK") return num(t.k);
        return num(t.c);  // {} and {temperatureC}
      },
      [](const std::string&) { return std::string{}; }));
}

// hwmon-path and hwmon-path-abs take a string or a list of strings.
[[nodiscard]] constexpr std::vector<std::string> paths_of(const json::Value& v) {
  std::vector<std::string> out;
  if (v.string()) out.push_back(*v.string());
  else if (v.array())
    for (const auto& item : *v.array())
      if (item.string()) out.push_back(*item.string());
  return out;
}

[[nodiscard]] constexpr sys::TemperatureSource temperature_source(const TemperatureConfig& cfg) {
  return {cfg.hwmon_by_name, cfg.hwmon_name, cfg.input_filename, paths_of(cfg.hwmon_path), paths_of(cfg.hwmon_path_abs),
          cfg.thermal_zone.value_or(0)};
}

}  // namespace nbar::modules
