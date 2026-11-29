#pragma once

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "config/json.hpp"
#include "format.hpp"
#include "modules/modules.hpp"

// battery and backlight: sysfs readings in, what the modules show out, following Waybar's
// battery.cpp (one battery) and backlight.cpp. Reading the files is the caller's job.
namespace nbar::modules {

// One battery directory under /sys/class/power_supply, as read. Units are the kernel's:
// µWh, µAh, µW, µA, µV, seconds; any file may be missing.
struct BatteryFiles {
  std::optional<std::string> status;
  std::optional<std::int64_t> capacity, energy_now, energy_full, energy_full_design, charge_now, charge_full,
      charge_full_design, power_now, current_now, voltage_now, time_to_empty_now, time_to_full_now, cycle_count;
  friend constexpr bool operator==(const BatteryFiles&, const BatteryFiles&) = default;
};

struct AdapterFiles {
  std::optional<bool> online;
  std::optional<std::string> status;
  friend constexpr bool operator==(const AdapterFiles&, const AdapterFiles&) = default;
};

// Waybar's battery fields; timeTo and eta are its tooltip's (they show in a label too).
inline constexpr std::string_view battery_fields[] = {"", "capacity", "power", "icon", "time", "cycles", "health", "timeTo", "eta"};

struct BatteryOptions {
  bool design_capacity = false;
  std::optional<std::int32_t> full_at = std::nullopt;
  bool full_at_plugged = false;
  bool has_adapter = false;
};

// What the battery is doing, in exact units.
struct BatteryInfo {
  std::int32_t capacity = 0;       // percent, 0..100
  std::string status = "Unknown";  // Charging, Discharging, Full, Not charging, Plugged, Unknown
  std::int64_t power_uw = 0;
  std::int64_t seconds = 0;        // to empty when discharging, to full when charging; 0 unknown
  std::int64_t cycles = 0;
  std::optional<std::int64_t> health_tenths;  // full / design, in tenths of a percent
  friend constexpr bool operator==(const BatteryInfo&, const BatteryInfo&) = default;
};

namespace detail {

[[nodiscard]] constexpr std::int64_t abs64(std::int64_t v) { return v < 0 ? -v : v; }

// round(100 * a / b), half away from zero, as Waybar's lround/round of the float ratio.
[[nodiscard]] constexpr std::int64_t percent_of(std::int64_t a, std::int64_t b) {
  return (200 * a + b) / (2 * b);
}

}  // namespace detail

[[nodiscard]] constexpr BatteryInfo battery_info(const BatteryFiles& f, const AdapterFiles& a, const BatteryOptions& o) {
  using detail::abs64;
  BatteryInfo info;
  const auto current = f.current_now.transform(abs64);
  auto power = f.power_now.transform(abs64);

  // µV, from the first source that gives one (Waybar's order).
  auto volts = f.voltage_now;
  if (!volts && power && current && *current != 0) volts = 1'000'000 * *power / *current;
  if (!volts && f.energy_full_design && f.charge_full_design && *f.charge_full_design != 0)
    volts = 1'000'000 * *f.energy_full_design / *f.charge_full_design;
  if (!volts && f.energy_now && f.charge_now && *f.charge_now != 0) volts = 1'000'000 * *f.energy_now / *f.charge_now;

  std::optional<std::int64_t> capacity;
  if (f.charge_now && f.charge_full && *f.charge_full != 0) capacity = detail::percent_of(*f.charge_now, *f.charge_full);
  else if (f.energy_now && f.energy_full && *f.energy_full != 0) capacity = detail::percent_of(*f.energy_now, *f.energy_full);
  else capacity = f.capacity;

  // Energies in µWh, from charge and voltage where the driver reports µAh.
  const auto energy = [&](std::optional<std::int64_t> e, std::optional<std::int64_t> c) -> std::optional<std::int64_t> {
    if (e) return e;
    if (c && volts) return *c * *volts / 1'000'000;
    return std::nullopt;
  };
  const auto energy_now = energy(f.energy_now, f.charge_now);
  const auto energy_full = energy(f.energy_full, f.charge_full);
  const auto energy_design = energy(f.energy_full_design, f.charge_full_design);
  if (!power && volts && current) power = *volts * *current / 1'000'000;

  if (f.charge_full && f.charge_full_design && *f.charge_full_design != 0)
    info.health_tenths = (2000 * *f.charge_full + *f.charge_full_design) / (2 * *f.charge_full_design);
  else if (f.energy_full && f.energy_full_design && *f.energy_full_design != 0)
    info.health_tenths = (2000 * *f.energy_full + *f.energy_full_design) / (2 * *f.energy_full_design);
  info.cycles = f.cycle_count.value_or(0);
  info.power_uw = power.value_or(0);

  // Status: the battery's own, else the adapter's; Plugged when on mains but not charging.
  std::string status = f.status.value_or(a.status.value_or("Unknown"));
  const bool online = a.online.value_or(false);
  if (o.has_adapter && (status == "Discharging" || status == "Not charging") && online &&
      a.status.value_or("") != "Discharging")
    status = "Plugged";

  std::int64_t cap = capacity.value_or(0);
  if (cap <= 0 && energy_now && energy_full && *energy_full > 0) cap = detail::percent_of(*energy_now, *energy_full);
  if (o.design_capacity && energy_now && energy_design && *energy_design > 0)
    cap = detail::percent_of(*energy_now, *energy_design);
  if (o.full_at && *o.full_at > 0 && *o.full_at < 100) cap = detail::percent_of(cap, *o.full_at);
  cap = std::clamp<std::int64_t>(cap, 0, 100);
  if (cap == 100 && status == "Charging") status = "Full";

  if (status == "Discharging") {
    if (f.time_to_empty_now && *f.time_to_empty_now > 0) info.seconds = *f.time_to_empty_now;
    else if (power && energy_now && *power > 0) info.seconds = *energy_now * 3600 / *power;
  } else if (status == "Charging") {
    if (f.time_to_full_now && *f.time_to_full_now > 0) info.seconds = *f.time_to_full_now;
    else if (power && energy_now && energy_full && *power > 0 && *energy_full > *energy_now)
      info.seconds = (*energy_full - *energy_now) * 3600 / *power;
  }

  // Waybar's getAdapterStatus, for a battery that reports Unknown.
  if (status == "Unknown" && o.has_adapter) {
    if (cap == 100) status = "Full";
    else if (online && a.status.value_or("") != "Discharging") status = "Plugged";
    else status = "Discharging";
  }
  if (o.full_at_plugged && status == "Full" && online) status = "Plugged";
  info.capacity = static_cast<std::int32_t>(cap);
  info.status = std::move(status);
  return info;
}

// "Not charging" -> "not-charging", the CSS class and the format-<status> key.
[[nodiscard]] constexpr std::string status_class(std::string_view status) {
  std::string out;
  for (const char c : status) out.push_back(c == ' ' ? '-' : c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
  return out;
}

// Waybar's getState: states sorted by threshold; with `lesser` the lowest threshold at or
// above the value wins (battery: critical before warning), else the highest at or below it.
[[nodiscard]] constexpr std::string state_of(const json::Value& states, std::int64_t value, bool lesser) {
  std::vector<std::pair<std::string, std::int64_t>> list;
  if (const auto* o = states.object())
    for (const auto& m : *o)
      if (const auto n = m.value.number() ? m.value.number()->integer() : std::nullopt; n && *n >= 0)
        list.emplace_back(m.key, *n);
  std::ranges::stable_sort(list, [&](const auto& x, const auto& y) { return lesser ? x.second < y.second : x.second > y.second; });
  for (const auto& [name, threshold] : list)
    if (lesser ? value <= threshold : value >= threshold) return name;
  return {};
}

// Waybar's format-time: {H} hours, {M} minutes, {m} minutes zero-padded; empty under a minute.
[[nodiscard]] constexpr std::string time_text(std::int64_t seconds, const format::Template& fmt) {
  const std::int64_t h = seconds / 3600, m = seconds % 3600 / 60;
  if (h == 0 && m == 0) return {};
  return fmt.render(
      [&](std::string_view f) -> format::Arg {
        if (f == "H") return *json::Number::make(h, 0);
        if (f == "m") return (m < 10 ? "0" : "") + format::plain(*json::Number::make(m, 0));
        return *json::Number::make(m, 0);
      },
      [](const std::string&) { return std::string{}; });
}

// The format a state and status select: <prefix>-<status>-<state>, <prefix>-<status>,
// <prefix>-<state>, then fallback. prefix is "format" for the label, "tooltip-format" for the
// tooltip. section is the module's raw config.
[[nodiscard]] constexpr std::string pick_format(const json::Value& section, std::string_view status,
                                                std::string_view state, std::string_view fallback,
                                                std::string_view prefix = "format") {
  const auto get = [&](const std::string& key) -> std::optional<std::string> {
    const auto* v = section.find(key);
    if (v && v->string()) return *v->string();
    return std::nullopt;
  };
  const std::string p{prefix}, st{status}, sa{state};
  if (!st.empty() && !sa.empty())
    if (auto f = get(p + "-" + st + "-" + sa)) return *f;
  if (!st.empty())
    if (auto f = get(p + "-" + st)) return *f;
  if (!sa.empty())
    if (auto f = get(p + "-" + sa)) return *f;
  return std::string{fallback};
}

// A tooltip's base format: tooltip-format, else the module's default.
[[nodiscard]] constexpr std::string tooltip_base(const json::Value& section, std::string_view fallback) {
  const auto* v = section.find("tooltip-format");
  return v && v->string() ? *v->string() : std::string{fallback};
}

// The tooltip key, as Waybar reads it: true unless "tooltip": false.
[[nodiscard]] constexpr bool tooltip_enabled(const json::Value& tooltip) {
  return !(tooltip.boolean() && !*tooltip.boolean());
}

// The commands Waybar's battery "events" run for a change of state, and the new last event.
// Names are on-discharging-<state> / on-charging-<state> (the capacity when no state
// applies), and on-discharging / on-charging when the direction flips.
struct BatteryEvents {
  std::vector<std::string> commands;
  std::string last;
};

[[nodiscard]] constexpr BatteryEvents battery_events(const json::Value& events, std::string_view status_cls,
                                                     std::string_view state, std::int32_t capacity, std::string last) {
  BatteryEvents out{{}, std::move(last)};
  if (!events.object() || events.object()->empty()) return out;
  const std::string dir = status_cls == "discharging" ? "on-discharging" : "on-charging";
  const std::string name =
      dir + "-" + (state.empty() ? format::plain(*json::Number::make(capacity, 0)) : std::string{state});
  if (name == out.last) return out;
  const auto add = [&](const std::string& key) {
    const auto* v = events.find(key);
    if (v && v->string() && !v->string()->empty()) out.commands.push_back(*v->string());
  };
  add(name);
  if (!out.last.empty() && out.last[3] != name[3]) add(dir);  // 'd'ischarging vs 'c'harging
  out.last = name;
  return out;
}

// The backlight device Waybar picks: the named one, else the backlight with the largest
// max_brightness (earliest by name on a tie).
struct BacklightDevice {
  std::string name;
  std::int64_t brightness = 0, max = 0;
  friend constexpr bool operator==(const BacklightDevice&, const BacklightDevice&) = default;
};

[[nodiscard]] constexpr std::optional<std::size_t> pick_backlight(const std::vector<BacklightDevice>& devices,
                                                                  const std::optional<std::string>& preferred) {
  if (preferred)
    for (std::size_t i = 0; i < devices.size(); ++i)
      if (devices[i].name == *preferred) return i;
  std::optional<std::size_t> best;
  for (std::size_t i = 0; i < devices.size(); ++i)
    if (!best || devices[i].max > devices[*best].max) best = i;
  return best;
}

// amdgpu and Apple panels report a stale actual_brightness, so Waybar reads brightness.
[[nodiscard]] constexpr std::string_view brightness_file(std::string_view device) {
  return device.starts_with("amdgpu_bl") || device == "apple-panel-bl" ? "brightness" : "actual_brightness";
}

[[nodiscard]] constexpr std::int32_t backlight_percent(const BacklightDevice& d) {
  if (d.max <= 0) return 100;
  return static_cast<std::int32_t>(std::clamp<std::int64_t>(detail::percent_of(std::max<std::int64_t>(0, d.brightness), d.max), 0, 100));
}

// A sysfs attribute's text without its trailing newline.
[[nodiscard]] constexpr std::string_view trim_line(std::string_view s) {
  while (!s.empty() && (s.back() == '\n' || s.back() == ' ')) s.remove_suffix(1);
  return s;
}

[[nodiscard]] constexpr std::optional<std::int64_t> to_int(std::string_view s) {
  s = trim_line(s);
  std::int64_t v = 0;
  const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
  if (ec != std::errc{} || end != s.data() + s.size()) return std::nullopt;
  return v;
}

// read(path) gives a file's contents or nullopt; dir ends without a slash.
template <class Read>
[[nodiscard]] constexpr BatteryFiles read_battery(const std::string& dir, Read&& read) {
  const auto num = [&](std::string_view file) {
    return read(dir + "/" + std::string{file}).and_then([](const std::string& s) { return to_int(s); });
  };
  BatteryFiles f;
  f.status = read(dir + "/status").transform([](const std::string& s) { return std::string{trim_line(s)}; });
  f.capacity = num("capacity"), f.energy_now = num("energy_now"), f.energy_full = num("energy_full");
  f.energy_full_design = num("energy_full_design"), f.charge_now = num("charge_now"), f.charge_full = num("charge_full");
  f.charge_full_design = num("charge_full_design"), f.power_now = num("power_now");
  f.current_now = num("current_now");
  if (!f.current_now) f.current_now = num("current_avg");
  f.voltage_now = num("voltage_now");
  if (!f.voltage_now) f.voltage_now = num("voltage_avg");
  f.time_to_empty_now = num("time_to_empty_now"), f.time_to_full_now = num("time_to_full_now");
  f.cycle_count = num("cycle_count");
  return f;
}

template <class Read>
[[nodiscard]] constexpr AdapterFiles read_adapter(const std::string& dir, Read&& read) {
  AdapterFiles a;
  a.online = read(dir + "/online").and_then([](const std::string& s) { return to_int(s); }).transform([](std::int64_t v) {
    return v != 0;
  });
  a.status = read(dir + "/status").transform([](const std::string& s) { return std::string{trim_line(s)}; });
  return a;
}

// A power_supply entry: its directory name and its type file.
struct Supply {
  std::string name, type;
  friend constexpr bool operator==(const Supply&, const Supply&) = default;
};

// The named entry, else the first (by name) of the given types. Deterministic where Waybar
// sums every battery and takes whichever adapter it lists last.
[[nodiscard]] constexpr std::optional<std::string> pick_supply(std::vector<Supply> supplies,
                                                               const std::optional<std::string>& named,
                                                               std::initializer_list<std::string_view> types) {
  std::ranges::sort(supplies, {}, &Supply::name);
  for (const auto& s : supplies) {
    if (named) {
      if (s.name == *named) return s.name;
    } else if (std::ranges::find(types, std::string_view{s.type}) != types.end()) {
      return s.name;
    }
  }
  return std::nullopt;
}

}  // namespace nbar::modules
