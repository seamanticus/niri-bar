#pragma once

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "config/json.hpp"

// cpu, memory and temperature: /proc and /sys text in, Waybar's values out, in exact integer
// arithmetic where Waybar uses float.
namespace nbar::sys {

namespace detail {

[[nodiscard]] constexpr std::vector<std::string_view> fields(std::string_view line) {
  std::vector<std::string_view> out;
  std::size_t i = 0;
  while (i < line.size()) {
    while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
    const auto start = i;
    while (i < line.size() && line[i] != ' ' && line[i] != '\t') ++i;
    if (i > start) out.push_back(line.substr(start, i - start));
  }
  return out;
}

[[nodiscard]] constexpr std::optional<std::uint64_t> to_u64(std::string_view s) {
  std::uint64_t v = 0;
  const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
  if (ec != std::errc{} || end != s.data() + s.size()) return std::nullopt;
  return v;
}

template <class F>
constexpr void lines(std::string_view text, F&& f) {
  while (!text.empty()) {
    const auto nl = text.find('\n');
    f(text.substr(0, nl));
    text = nl == text.npos ? std::string_view{} : text.substr(nl + 1);
  }
}

// a / b rounded half away from zero (b > 0).
[[nodiscard]] constexpr std::int64_t div_round(std::int64_t a, std::int64_t b) {
  return a >= 0 ? (2 * a + b) / (2 * b) : -((-2 * a + b) / (2 * b));
}

}  // namespace detail

// One /proc/stat line: idle (idle + iowait) and total jiffies. An offline CPU is {0, 0}.
struct CpuTimes {
  std::uint64_t idle = 0, total = 0;
  friend constexpr bool operator==(CpuTimes, CpuTimes) = default;
};

// Index 0 is the whole machine, 1.. the cores in order. Cores missing from /proc/stat (offline)
// are filled in up to the last one /sys/devices/system/cpu/present lists, as Waybar does.
[[nodiscard]] constexpr std::vector<CpuTimes> parse_stat(std::string_view stat, std::string_view present) {
  std::vector<CpuTimes> out;
  detail::lines(stat, [&](std::string_view line) {
    if (!line.starts_with("cpu")) return;
    const auto f = detail::fields(line);
    if (f.empty()) return;
    if (f[0] != "cpu") {
      const auto n = detail::to_u64(f[0].substr(3));
      if (!n || out.empty() || *n > 4096) return;
      while (out.size() < *n + 1) out.push_back({});  // offline cores before this one
    }
    CpuTimes t;
    std::vector<std::uint64_t> v;
    for (std::size_t i = 1; i < f.size(); ++i)
      if (const auto x = detail::to_u64(f[i])) v.push_back(*x);
    if (v.size() >= 5) {
      t.idle = v[3] + v[4];
      for (const auto x : v) t.total += x;
    }
    out.push_back(t);
  });
  const auto sep = present.find_last_of("-,");
  if (const auto last = detail::to_u64(present.substr(sep == present.npos ? 0 : sep + 1));
      last && !out.empty() && *last < 4096)
    while (out.size() < *last + 2) out.push_back({});
  return out;
}

// Percent busy per entry, truncated as Waybar truncates; 0 for an offline core or no time
// passed. With a different count (hotplug) only the total is computed.
[[nodiscard]] constexpr std::vector<std::int32_t> cpu_usage(const std::vector<CpuTimes>& before,
                                                            const std::vector<CpuTimes>& after) {
  std::vector<std::int32_t> out;
  const auto usage = [](CpuTimes a, CpuTimes b) -> std::int32_t {
    if (b.total <= a.total || b.idle < a.idle) return 0;
    const auto dt = b.total - a.total, di = std::min(b.idle - a.idle, dt);
    return static_cast<std::int32_t>(100 * (dt - di) / dt);
  };
  if (before.size() != after.size()) {
    if (!before.empty() && !after.empty()) out.push_back(usage(before[0], after[0]));
    return out;
  }
  for (std::size_t i = 0; i < after.size(); ++i)
    out.push_back(i > 0 && (after[i].total == 0 || before[i].total == 0) ? 0 : usage(before[i], after[i]));
  return out;
}

// /proc/cpuinfo's "cpu MHz" lines, whole MHz (Waybar truncates with strtol).
[[nodiscard]] constexpr std::vector<std::int64_t> parse_mhz(std::string_view cpuinfo) {
  std::vector<std::int64_t> out;
  detail::lines(cpuinfo, [&](std::string_view line) {
    if (!line.starts_with("cpu MHz")) return;
    auto v = line.substr(line.find(':') == line.npos ? line.size() : line.find(':') + 1);
    while (!v.empty() && v.front() == ' ') v.remove_prefix(1);
    v = v.substr(0, v.find('.'));
    if (const auto n = detail::to_u64(v)) out.push_back(static_cast<std::int64_t>(*n));
  });
  return out;
}

// Average, min and max in GHz with two decimals, rounded up (Waybar's ceil(MHz / 10) / 100).
struct Frequencies {
  json::Number avg, min, max;
};

[[nodiscard]] constexpr Frequencies frequencies(const std::vector<std::int64_t>& mhz) {
  const auto ghz = [](std::int64_t sum, std::int64_t n) {
    return *json::Number::make((sum + 10 * n - 1) / (10 * n), -2);  // ceil(sum / n / 10) hundredths
  };
  if (mhz.empty()) return {};
  std::int64_t sum = 0;
  for (const auto m : mhz) sum += m;
  return {ghz(sum, static_cast<std::int64_t>(mhz.size())), ghz(std::ranges::min(mhz), 1), ghz(std::ranges::max(mhz), 1)};
}

// /proc/loadavg's three averages, exactly as printed.
[[nodiscard]] constexpr std::optional<std::array<json::Number, 3>> parse_loadavg(std::string_view text) {
  const auto f = detail::fields(text.substr(0, text.find('\n')));
  if (f.size() < 3) return std::nullopt;
  std::array<json::Number, 3> out{};
  for (std::size_t i = 0; i < 3; ++i) {
    const auto v = json::parse(f[i]);
    if (!v || !v->number()) return std::nullopt;
    out[i] = *v->number();
  }
  return out;
}

// /proc/meminfo, in kiB (the file says kB but means 1024 bytes).
struct Meminfo {
  std::int64_t total = 0, available = 0, swap_total = 0, swap_free = 0;
  friend constexpr bool operator==(Meminfo, Meminfo) = default;
};

[[nodiscard]] constexpr Meminfo parse_meminfo(std::string_view text) {
  std::int64_t total = 0, avail = -1, free = 0, buffers = 0, cached = 0, reclaimable = 0, shmem = 0, zfs = 0,
               swap_total = 0, swap_free = 0;
  detail::lines(text, [&](std::string_view line) {
    const auto f = detail::fields(line);
    if (f.size() < 2) return;
    const auto v = detail::to_u64(f[1]);
    if (!v || *v > (std::uint64_t{1} << 50)) return;
    const auto n = static_cast<std::int64_t>(*v);
    const std::string_view k = f[0];
    if (k == "MemTotal:") total = n;
    else if (k == "MemAvailable:") avail = n;
    else if (k == "MemFree:") free = n;
    else if (k == "Buffers:") buffers = n;
    else if (k == "Cached:") cached = n;
    else if (k == "SReclaimable:") reclaimable = n;
    else if (k == "Shmem:") shmem = n;
    else if (k == "zfs_size:") zfs = n;
    else if (k == "SwapTotal:") swap_total = n;
    else if (k == "SwapFree:") swap_free = n;
  });
  // MemAvailable since Linux 3.14; before it, Waybar's estimate.
  const auto available = (avail >= 0 ? avail : free + buffers + cached + reclaimable - shmem) + zfs;
  return {total, std::clamp<std::int64_t>(available, 0, total), swap_total, std::clamp<std::int64_t>(swap_free, 0, swap_total)};
}

// Memory units: kiB per unit as a fraction, Waybar's table.
struct Unit {
  std::string_view name;
  std::int64_t num, den;  // one unit = num / den kiB
};
inline constexpr Unit units[] = {{"B", 1, 1024},          {"kB", 1000, 1024},           {"kiB", 1, 1},
                                 {"MB", 1'000'000, 1024}, {"MiB", 1024, 1},             {"GB", 1'000'000'000, 1024},
                                 {"GiB", 1 << 20, 1},     {"TB", 1'000'000'000'000, 1024}, {"TiB", 1 << 30, 1}};

[[nodiscard]] constexpr std::optional<Unit> unit_named(std::string_view name) {
  for (const auto& u : units)
    if (u.name == name) return u;
  return std::nullopt;
}

// kiB in the unit, rounded to hundredths as Waybar pre-rounds.
[[nodiscard]] constexpr json::Number in_unit(std::int64_t kib, Unit u) {
  return *json::Number::make(detail::div_round(kib * 100 * u.den, u.num), -2);
}

// Integer percent used, truncated as Waybar computes it; 0 when total is 0.
[[nodiscard]] constexpr std::int32_t used_percent(std::int64_t total, std::int64_t free) {
  return total > 0 ? static_cast<std::int32_t>(100 * (total - free) / total) : 0;
}

// A hwmon or thermal-zone temp file: millidegrees Celsius.
struct Temperature {
  std::int32_t c, f, k;
  friend constexpr bool operator==(Temperature, Temperature) = default;
};

[[nodiscard]] constexpr std::optional<Temperature> parse_temperature(std::string_view text) {
  text = text.substr(0, text.find('\n'));
  std::int64_t m = 0;
  const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), m);
  if (ec != std::errc{} || end == text.data() || m < -300'000 || m > 1'000'000) return std::nullopt;
  using detail::div_round;
  return Temperature{static_cast<std::int32_t>(div_round(m, 1000)), static_cast<std::int32_t>(div_round(9 * m + 160'000, 5000)),
                     static_cast<std::int32_t>(div_round(m + 273'150, 1000))};
}

// Where the temperature module reads, in Waybar's order: hwmon-by-name (a substring of the
// hwmon's name) with input-filename; the first hwmon-path that exists; with input-filename,
// the first hwmon* entry of the first hwmon-path-abs directory (by name, so the choice is
// stable); hwmon-name (exact) with input-filename; else thermal_zone<N>/temp. list(dir) gives
// a directory's entry names (empty if it is not one), read(path) a file, exists(path) whether
// a file exists.
struct TemperatureSource {
  std::optional<std::string> hwmon_by_name = std::nullopt, hwmon_name = std::nullopt, input_filename = std::nullopt;
  std::vector<std::string> hwmon_path = {}, hwmon_path_abs = {};
  std::int32_t thermal_zone = 0;
};

template <class List, class Read, class Exists>
[[nodiscard]] constexpr std::optional<std::string> temperature_path(const TemperatureSource& s, List&& list, Read&& read,
                                                                    Exists&& exists) {
  constexpr std::string_view hwmon = "/sys/class/hwmon";
  const auto hwmon_dirs = [&] {
    auto names = list(std::string{hwmon});
    std::ranges::sort(names);
    return names;
  };
  const auto name_of = [&](const std::string& dir) {
    auto t = read(std::string{hwmon} + "/" + dir + "/name").value_or("");
    return std::string{std::string_view{t}.substr(0, std::string_view{t}.find('\n'))};
  };
  if (s.hwmon_by_name && s.input_filename) {
    for (const auto& d : hwmon_dirs()) {
      const auto input = std::string{hwmon} + "/" + d + "/" + *s.input_filename;
      if (exists(input) && name_of(d).contains(*s.hwmon_by_name)) return input;
    }
    return std::nullopt;  // Waybar stops here too
  }
  for (const auto& p : s.hwmon_path)
    if (exists(p)) return p;
  if (s.input_filename)
    for (const auto& dir : s.hwmon_path_abs) {
      auto names = list(dir);
      std::ranges::sort(names);
      for (const auto& n : names)
        if (n.starts_with("hwmon")) return dir + "/" + n + "/" + *s.input_filename;
    }
  if (s.hwmon_name) {
    if (!s.input_filename) return std::nullopt;
    for (const auto& d : hwmon_dirs())
      if (name_of(d) == *s.hwmon_name) return std::string{hwmon} + "/" + d + "/" + *s.input_filename;
    return std::nullopt;
  }
  std::string zone;
  for (auto z = s.thermal_zone < 0 ? 0 : s.thermal_zone; ; z /= 10) {
    zone.insert(zone.begin(), static_cast<char>('0' + z % 10));
    if (z < 10) break;
  }
  return "/sys/class/thermal/thermal_zone" + zone + "/temp";
}

}  // namespace nbar::sys
