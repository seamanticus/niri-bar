// Compile-time checks of cpu, memory and temperature: /proc and /sys parsing (formats from
// Documentation/filesystems/proc.rst and sysfs-class-hwmon) and what the modules show.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "config/json.hpp"
#include "modules/system.hpp"
#include "sys/system.hpp"

namespace {

using namespace nbar;
using sys::CpuTimes;

constexpr std::string_view stat_before = "cpu  100 0 100 700 100 0 0 0 0 0\n"
                                         "cpu0 50 0 50 350 50 0 0 0 0 0\n"
                                         "cpu1 50 0 50 350 50 0 0 0 0 0\n"
                                         "intr 1234 0 0\nctxt 5678\n";
constexpr std::string_view stat_after = "cpu  200 0 200 1300 300 0 0 0 0 0\n"
                                        "cpu0 125 0 125 600 150 0 0 0 0 0\n"
                                        "cpu1 75 0 75 700 150 0 0 0 0 0\n";

// evidence: witnesses (idle is idle + iowait; total sums every column; non-cpu lines stop nothing)
static_assert(sys::parse_stat(stat_before, "0-1\n") ==
              std::vector<CpuTimes>{{800, 1000}, {400, 500}, {400, 500}});

// evidence: witnesses (usage per core: 1000 jiffies, 800 idle -> 20 %; cores 40 % and 0 %... truncated)
constexpr bool usage() {
  const auto u = sys::cpu_usage(sys::parse_stat(stat_before, "0-1"), sys::parse_stat(stat_after, "0-1"));
  // total: dt 1000 di 800 -> 20; cpu0: dt 500 di 350 -> 30; cpu1: dt 500 di 450 -> 10
  return u == std::vector<std::int32_t>{20, 30, 10};
}
static_assert(usage());
// evidence: witnesses (truncation: 2/3 busy is 66; no time passed is 0; a hotplug gives the total only)
static_assert(sys::cpu_usage({{0, 0}}, {{1, 3}}) == std::vector<std::int32_t>{66});
static_assert(sys::cpu_usage({{5, 10}}, {{5, 10}}) == std::vector<std::int32_t>{0});
static_assert(sys::cpu_usage({{0, 0}, {0, 0}}, {{1, 4}}) == std::vector<std::int32_t>{75});

// evidence: witnesses (offline cores: a gap inside /proc/stat and cores past its end from "present")
static_assert(sys::parse_stat("cpu 1 1 1 1 1\ncpu0 1 1 1 1 1\ncpu2 1 1 1 1 1\n", "0-3") ==
              std::vector<CpuTimes>{{2, 5}, {2, 5}, {}, {2, 5}, {}});
static_assert(sys::cpu_usage({{0, 10}, {0, 10}, {}}, {{5, 20}, {0, 20}, {}}) == std::vector<std::int32_t>{50, 100, 0});

// evidence: witnesses (GHz rounded up to hundredths; load as printed)
constexpr bool freq() {
  const auto f = sys::frequencies(sys::parse_mhz("processor\t: 0\ncpu MHz\t\t: 2994.373\n\ncpu MHz\t\t: 400.000\ncpu MHz : 5001.9\n"));
  return sys::parse_mhz("cpu MHz : 2994.373\n") == std::vector<std::int64_t>{2994} && f.max == *json::Number::make(501, -2) &&
         f.min == *json::Number::make(40, -2) && f.avg == *json::Number::make(280, -2) /* 8395 / 3 = 2798.3 -> 2.80 */ &&
         sys::frequencies({}).max == json::Number{};
}
static_assert(freq());
static_assert(sys::parse_loadavg("0.52 1.04 0.98 2/1234 5678\n") ==
              std::array<json::Number, 3>{*json::Number::make(52, -2), *json::Number::make(104, -2), *json::Number::make(98, -2)});
static_assert(!sys::parse_loadavg("0.5\n"));

constexpr std::string_view meminfo = "MemTotal:       32000000 kB\nMemFree:         1000000 kB\n"
                                     "MemAvailable:   20000000 kB\nBuffers:          500000 kB\n"
                                     "SwapTotal:       8000000 kB\nSwapFree:        6000000 kB\nHugePages_Total:       0\n";

// evidence: witnesses (MemAvailable used; the old-kernel estimate without it)
static_assert(sys::parse_meminfo(meminfo) == sys::Meminfo{32'000'000, 20'000'000, 8'000'000, 6'000'000});
static_assert(sys::parse_meminfo("MemTotal: 100 kB\nMemFree: 10 kB\nBuffers: 5 kB\nCached: 20 kB\nSReclaimable: 5 kB\nShmem: 10 kB\n")
                  .available == 30);

// evidence: witnesses (the real config's {used:0.1f}: 12000000 kiB is 11.44 GiB, shown as 11.4)
constexpr std::string memory(std::string_view fmt, std::string_view extra = "") {
  modules::MemoryConfig cfg;
  cfg.format = std::string{fmt};
  const auto section = *json::parse("{" + std::string{extra} + "}");
  if (const auto* u = section.find("unit")) cfg.unit = *u->string();
  if (const auto* st = section.find("states")) cfg.states = *st;
  return modules::memory_text(sys::parse_meminfo(meminfo), cfg, section);
}
static_assert(memory("{used:0.1f}") == "11.4");
static_assert(memory("{used} {total} {avail}") == "11.44 30.52 19.07");
static_assert(memory("{}% {swapPercentage}% {swapState}") == "37% 25% On");
static_assert(memory("{used:0.0f}", R"("unit": "GB")") == "12");
static_assert(memory("{used}", R"("unit": "MiB")") == "11718.75");
static_assert(memory("{}", R"("states": {"warning": 30}, "format-warning": "W{}")") == "W37");

// evidence: witnesses (the real config's cpu format {usage:>2}; core fields; states)
constexpr std::string cpu(std::string_view fmt, std::vector<std::int32_t> usage, std::string_view extra = "") {
  modules::CpuConfig cfg;
  cfg.format = std::string{fmt};
  const auto section = *json::parse("{" + std::string{extra} + "}");
  if (const auto* st = section.find("states")) cfg.states = *st;
  if (const auto* ic = section.find("format-icons")) cfg.format_icons = *ic;
  modules::CpuReading r{std::move(usage), {*json::Number::make(5, -1), {}, {}}, {}};
  return modules::cpu_text(r, cfg, section);
}
static_assert(cpu("{usage:>2}", {7, 3, 11}) == " 7" && cpu("{usage:>2}", {42}) == "42");
static_assert(cpu("{usage0}/{usage1}/{usage9} {load}", {7, 3, 11}) == "3/11/0 0.5");
static_assert(cpu("{icons}", {50, 10, 90}, R"("format-icons": ["a", "b"])") == "ab");
static_assert(cpu("{}", {95}, R"("states": {"critical": 90}, "format-critical": "HOT {usage}")") == "HOT 95");

// evidence: witnesses (no formats; usage only; load and frequency in format, tooltip and state formats;
// format-icons ignored; an unparsable format reads everything)
constexpr modules::CpuSources sources(std::string_view members) {
  return modules::cpu_sources(*json::parse("{" + std::string{members} + "}"));
}
static_assert(sources("") == modules::CpuSources{false, false});
static_assert(sources(R"("format": "{usage:>2}", "interval": 1)") == modules::CpuSources{false, false});
static_assert(sources(R"("format": "{load5}")") == modules::CpuSources{true, false});
static_assert(sources(R"("tooltip-format": "{max_frequency}")") == modules::CpuSources{false, true});
static_assert(sources(R"("format-critical": "{load}", "tooltip-format-warning": "{avg_frequency}")") ==
              modules::CpuSources{true, true});
static_assert(sources(R"("format-icons": "{load}")") == modules::CpuSources{false, false});
static_assert(sources(R"("format": "{usage")") == modules::CpuSources{true, true});
static_assert(modules::is_core_field("usage12") && modules::is_core_field("icon0") && !modules::is_core_field("usage") &&
              !modules::is_core_field("usagex") && !modules::is_core_field("icons"));

// evidence: witnesses (millidegrees: rounding half away from zero, °F and K, negative, garbage)
static_assert(sys::parse_temperature("54500\n") == sys::Temperature{55, 130, 328});
static_assert(sys::parse_temperature("54499\n") == sys::Temperature{54, 130, 328});
static_assert(sys::parse_temperature("-1500\n") == sys::Temperature{-2, 29, 272});
static_assert(!sys::parse_temperature("hot\n") && !sys::parse_temperature(""));

// evidence: witnesses (the real config: critical-threshold 90 turns the label critical; icon scale)
constexpr std::string temperature(std::int32_t c, std::string_view extra = "") {
  modules::TemperatureConfig cfg;
  cfg.format = "{temperatureC}°C";
  cfg.critical_threshold = 90;
  const auto section = *json::parse("{" + std::string{extra} + "}");
  if (const auto* ic = section.find("format-icons")) cfg.format_icons = *ic;
  if (const auto* f = section.find("format")) cfg.format = *f->string();
  return modules::temperature_text({c, 0, 0}, cfg, section);
}
static_assert(temperature(54) == "54°C" && temperature(91, R"("format-critical": "!{temperatureC}")") == "!91");
static_assert(temperature(44, R"("format": "{icon}", "format-icons": ["a", "b", "c"])") == "b");  // 90 / 3 = 30 per icon
static_assert(modules::temperature_state(90, {}).empty());

// A tiny filesystem for temperature_path.
struct Fs {
  std::vector<std::pair<std::string_view, std::string_view>> files;
  std::vector<std::pair<std::string_view, std::vector<std::string>>> dirs;
  constexpr auto list() const {
    return [this](const std::string& d) {
      for (const auto& [p, names] : dirs)
        if (p == d) return names;
      return std::vector<std::string>{};
    };
  }
  constexpr auto read() const {
    return [this](const std::string& path) -> std::optional<std::string> {
      for (const auto& [p, t] : files)
        if (p == path) return std::string{t};
      return std::nullopt;
    };
  }
  constexpr auto exists() const {
    return [this](const std::string& path) { return read()(path).has_value(); };
  }
};

constexpr std::optional<std::string> path_for(const sys::TemperatureSource& s) {
  Fs fs;
  fs.files = {{"/sys/class/hwmon/hwmon2/name", "k10temp\n"}, {"/sys/class/hwmon/hwmon2/temp1_input", "50000\n"},
              {"/sys/class/hwmon/hwmon0/name", "acpitz\n"}, {"/sys/class/hwmon/hwmon0/temp1_input", "40000\n"},
              {"/sys/x/temp", "1\n"}};
  fs.dirs = {{"/sys/class/hwmon", {"hwmon2", "hwmon0"}},
             {"/sys/devices/pci0000:00/0000:00:18.3/hwmon", {"hwmon2"}}};
  return sys::temperature_path(s, fs.list(), fs.read(), fs.exists());
}

// evidence: witnesses (the real config's hwmon-path-abs; each other source; Waybar's precedence)
static_assert(path_for({.input_filename = "temp1_input", .hwmon_path_abs = {"/sys/devices/pci0000:00/0000:00:18.3/hwmon"}}) ==
              "/sys/devices/pci0000:00/0000:00:18.3/hwmon/hwmon2/temp1_input");
static_assert(path_for({.hwmon_by_name = "k10", .input_filename = "temp1_input"}) == "/sys/class/hwmon/hwmon2/temp1_input");
static_assert(path_for({.hwmon_name = "acpitz", .input_filename = "temp1_input"}) == "/sys/class/hwmon/hwmon0/temp1_input");
static_assert(path_for({.hwmon_name = "k10", .input_filename = "temp1_input"}) == std::nullopt);  // exact name only
static_assert(path_for({.hwmon_path = {"/nope", "/sys/x/temp"}}) == "/sys/x/temp");
static_assert(path_for({.thermal_zone = 12}) == "/sys/class/thermal/thermal_zone12/temp");
static_assert(path_for({}) == "/sys/class/thermal/thermal_zone0/temp");
static_assert(path_for({.hwmon_by_name = "nvme", .input_filename = "temp1_input", .thermal_zone = 1}) == std::nullopt);

// evidence: witnesses (tooltips: Waybar's defaults per module, tooltip-format, tooltip-format-<state>)
constexpr bool tooltips() {
  modules::CpuReading r{{7, 3, 11}, {}, {}};
  modules::CpuConfig cpu_cfg;
  const auto none = *json::parse("{}");
  const auto cpu_fmt = *json::parse(R"({"tooltip-format": "{usage}% / {usage1}%"})");
  modules::MemoryConfig mem_cfg;
  modules::TemperatureConfig t_cfg;
  t_cfg.critical_threshold = 90;
  const auto t_states = *json::parse(R"({"tooltip-format": "T {temperatureC}", "tooltip-format-critical": "HOT {temperatureC}"})");
  return modules::cpu_text(r, cpu_cfg, none, true) == "Total: 7%\nCore0: 3%\nCore1: 11%" &&
         modules::cpu_text(r, cpu_cfg, cpu_fmt, true) == "7% / 11%" &&
         modules::memory_text(sys::parse_meminfo(meminfo), mem_cfg, none, true) == "11.4GiB used" &&
         modules::temperature_text({54, 0, 0}, t_cfg, none, true) == "54°C" &&
         modules::temperature_text({54, 0, 0}, t_cfg, t_states, true) == "T 54" &&
         modules::temperature_text({95, 0, 0}, t_cfg, t_states, true) == "HOT 95";
}
static_assert(tooltips());

}  // namespace
