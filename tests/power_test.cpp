// Compile-time checks of the battery and backlight logic and the uevent parser. Battery cases
// follow the sysfs units of Documentation/ABI/testing/sysfs-class-power: µWh, µAh, µW, µA, µV.

#include <cstddef>
#include <cstdint>
#include <utility>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "config/json.hpp"
#include "format.hpp"
#include "modules/power.hpp"
#include "sys/uevent.hpp"

namespace {

using namespace nbar;
using modules::AdapterFiles;
using modules::BatteryFiles;
using modules::BatteryInfo;
using modules::BatteryOptions;

constexpr AdapterFiles on_mains{true, "Not charging"};
constexpr AdapterFiles unplugged{false, "Not charging"};

// evidence: witnesses (energy-reporting battery, discharging: capacity, design capacity, time, health)
constexpr bool energy_battery() {
  BatteryFiles f;
  f.status = "Discharging", f.energy_now = 30'000'000, f.energy_full = 50'000'000, f.energy_full_design = 60'000'000;
  f.power_now = 10'000'000, f.cycle_count = 120;
  const auto plain = modules::battery_info(f, unplugged, {.has_adapter = true});
  const auto design = modules::battery_info(f, unplugged, {.design_capacity = true, .has_adapter = true});
  return plain == BatteryInfo{60, "Discharging", 10'000'000, 3 * 3600, 120, 833} && design.capacity == 50;
}
static_assert(energy_battery());

// evidence: witnesses (capacity rounds half away from zero: 66.5 % is 67, 66.4 % is 66)
constexpr std::int32_t capacity_of(std::int64_t now, std::int64_t full) {
  BatteryFiles f;
  f.status = "Discharging", f.energy_now = now, f.energy_full = full;
  return modules::battery_info(f, unplugged, {}).capacity;
}
static_assert(capacity_of(665, 1000) == 67 && capacity_of(664, 1000) == 66 && capacity_of(1, 3) == 33 && capacity_of(2, 3) == 67);

// evidence: witnesses (charge-reporting battery: µAh through the voltage; time from time_to_full_now)
constexpr bool charge_battery() {
  BatteryFiles f;
  f.status = "Charging", f.charge_now = 2'000'000, f.charge_full = 4'000'000, f.charge_full_design = 5'000'000;
  f.voltage_now = 12'000'000, f.current_now = -1'500'000, f.time_to_full_now = 5400;
  const auto i = modules::battery_info(f, on_mains, {.has_adapter = true});
  return i.capacity == 50 && i.power_uw == 18'000'000 && i.seconds == 5400 && i.health_tenths == 800 &&
         modules::battery_info(f, on_mains, {.design_capacity = true, .has_adapter = true}).capacity == 40;
}
static_assert(charge_battery());

// evidence: witnesses (status rules: Plugged on mains, Full at 100, adapter fallback, full-at, full-at-plugged)
constexpr std::string status_of(std::string_view status, std::int64_t capacity, AdapterFiles a, BatteryOptions o = {.has_adapter = true}) {
  BatteryFiles f;
  f.status = std::string{status}, f.capacity = capacity;
  return modules::battery_info(f, a, o).status;
}
static_assert(status_of("Not charging", 80, on_mains) == "Plugged");
static_assert(status_of("Not charging", 80, unplugged) == "Not charging");
static_assert(status_of("Discharging", 80, AdapterFiles{true, "Discharging"}) == "Discharging");
static_assert(status_of("Charging", 100, on_mains) == "Full");
static_assert(status_of("Unknown", 100, on_mains) == "Full" && status_of("Unknown", 40, on_mains) == "Plugged" &&
              status_of("Unknown", 40, unplugged) == "Discharging");
static_assert(status_of("Unknown", 40, unplugged, {}) == "Unknown");  // no adapter: left as reported
static_assert(status_of("Full", 100, on_mains, {.full_at_plugged = true, .has_adapter = true}) == "Plugged");
constexpr std::int32_t capacity_full_at(std::int64_t cap, std::int32_t full_at) {
  BatteryFiles f;
  f.status = "Discharging", f.capacity = cap;
  return modules::battery_info(f, unplugged, {.full_at = full_at, .has_adapter = true}).capacity;
}
static_assert(capacity_full_at(64, 80) == 80 && capacity_full_at(80, 80) == 100 && capacity_full_at(90, 80) == 100 &&
              capacity_full_at(50, 100) == 50);

// evidence: witnesses (missing data: no files at all, capacity file only, zero power gives no time)
static_assert(modules::battery_info({}, {}, {}) == BatteryInfo{});
constexpr bool sparse() {
  BatteryFiles f;
  f.status = "Discharging", f.capacity = 42, f.energy_now = 1'000'000, f.power_now = 0;
  const auto i = modules::battery_info(f, unplugged, {});
  return i.capacity == 42 && i.seconds == 0 && !i.health_tenths;
}
static_assert(sparse());

// evidence: witnesses (the real config's states: 35 warning, 15 critical)
constexpr bool states() {
  const auto s = *json::parse(R"({"warning": 35, "critical": 15})");
  return modules::state_of(s, 10, true) == "critical" && modules::state_of(s, 15, true) == "critical" &&
         modules::state_of(s, 16, true) == "warning" && modules::state_of(s, 35, true) == "warning" &&
         modules::state_of(s, 36, true).empty() && modules::state_of(s, 90, false) == "warning" &&
         modules::state_of(s, 20, false) == "critical" && modules::state_of(s, 10, false).empty() &&
         modules::state_of(*json::parse("null"), 10, true).empty();
}
static_assert(states());

// evidence: witnesses (format choice: status-state, status, state, format)
constexpr bool formats() {
  const auto cfg = *json::parse(
      R"({"format": "F", "format-charging": "C", "format-plugged": "P", "format-warning": "W", "format-charging-critical": "CC"})");
  return modules::pick_format(cfg, "charging", "", "x") == "C" && modules::pick_format(cfg, "charging", "critical", "x") == "CC" &&
         modules::pick_format(cfg, "discharging", "warning", "x") == "W" &&
         modules::pick_format(cfg, "discharging", "", "x") == "x" && modules::pick_format(cfg, "plugged", "warning", "x") == "P";
}
static_assert(formats());
static_assert(modules::status_class("Not charging") == "not-charging");

// evidence: witnesses (the real config's events: once per state, again after a direction flip)
constexpr bool events() {
  const auto ev = *json::parse(R"({"on-discharging-warning": "low", "on-discharging-critical": "very low",
                                   "on-charging": "charging again"})");
  auto e = modules::battery_events(ev, "discharging", "warning", 30, "");
  if (e.commands != std::vector<std::string>{"low"}) return false;
  e = modules::battery_events(ev, "discharging", "warning", 29, e.last);
  if (!e.commands.empty()) return false;  // same state: nothing
  e = modules::battery_events(ev, "discharging", "critical", 14, e.last);
  if (e.commands != std::vector<std::string>{"very low"}) return false;
  e = modules::battery_events(ev, "charging", "critical", 14, e.last);
  if (e.commands != std::vector<std::string>{"charging again"} || e.last != "on-charging-critical") return false;
  return modules::battery_events(ev, "charging", "", 40, e.last).last == "on-charging-40" &&
         modules::battery_events(*json::parse("{}"), "discharging", "warning", 30, "").commands.empty();
}
static_assert(events());

// evidence: witnesses (format-time: hours, minutes, padded minutes; under a minute is empty)
constexpr std::string time_of(std::int64_t s) { return modules::time_text(s, *format::Template::parse("{H}:{m} {M}")); }
static_assert(time_of(3725) == "1:02 2" && time_of(36000) == "10:00 0" && time_of(59).empty() && time_of(60) == "0:01 1");

// evidence: witnesses (backlight: the named device, else the largest max; percent rounding and edges)
constexpr bool backlight() {
  const std::vector<modules::BacklightDevice> d{{"acpi_video0", 5, 10}, {"amdgpu_bl1", 128, 255}, {"x", 1, 255}};
  return modules::pick_backlight(d, std::nullopt) == 1 && modules::pick_backlight(d, "acpi_video0") == 0 &&
         modules::pick_backlight(d, "missing") == 1 && !modules::pick_backlight({}, std::nullopt) &&
         modules::backlight_percent(d[1]) == 50 && modules::backlight_percent({"a", 0, 0}) == 100 &&
         modules::backlight_percent({"a", 300, 255}) == 100 && modules::backlight_percent({"a", -1, 255}) == 0 &&
         modules::brightness_file("amdgpu_bl1") == "brightness" && modules::brightness_file("intel_backlight") == "actual_brightness";
}
static_assert(backlight());

// evidence: witnesses (sysfs reading: newline, avg fallbacks, garbage, missing)
constexpr bool reads() {
  const std::pair<std::string_view, std::string_view> files[] = {{"/b/status", "Charging\n"}, {"/b/capacity", "77\n"},
                                                                  {"/b/current_avg", "-500\n"}, {"/b/voltage_now", "nope\n"},
                                                                  {"/a/online", "1\n"}};
  const auto read = [&](const std::string& p) -> std::optional<std::string> {
    for (const auto& [path, text] : files)
      if (path == p) return std::string{text};
    return std::nullopt;
  };
  const auto f = modules::read_battery("/b", read);
  const auto a = modules::read_adapter("/a", read);
  return f.status == "Charging" && f.capacity == 77 && f.current_now == -500 && !f.voltage_now && !f.energy_now &&
         a.online == true && !a.status;
}
static_assert(reads());

// evidence: witnesses (supply choice: bat named, else first battery by name; adapter types)
constexpr bool supplies() {
  const std::vector<modules::Supply> s{{"hidpp_battery_0", "Battery"}, {"BAT1", "Battery"}, {"BAT0", "Battery"},
                                       {"ucsi-source-psy-USBC000:001", "USB"}, {"AC", "Mains"}};
  return modules::pick_supply(s, std::nullopt, {"Battery"}) == "BAT0" && modules::pick_supply(s, "BAT1", {"Battery"}) == "BAT1" &&
         !modules::pick_supply(s, "BAT9", {"Battery"}) && modules::pick_supply(s, std::nullopt, {"Mains", "USB"}) == "AC";
}
static_assert(supplies());

// evidence: witnesses (uevents: a battery change, a backlight change, libudev's own messages, garbage)
// Messages hold NULs, so their length comes from the array, not from strlen.
template <std::size_t N>
constexpr std::string_view bytes(const char (&s)[N]) { return {s, N - 1}; }
static_assert(sys::parse_uevent(bytes("change@/devices/LNXSYSTM:00/PNP0C0A:00/power_supply/BAT0\0ACTION=change\0"
                                      "DEVPATH=/devices/LNXSYSTM:00/PNP0C0A:00/power_supply/BAT0\0SUBSYSTEM=power_supply\0"
                                      "POWER_SUPPLY_STATUS=Charging\0")) == sys::Uevent{"change", "power_supply", "BAT0"});
static_assert(sys::parse_uevent(bytes("change@/devices/x/backlight/intel_backlight\0SUBSYSTEM=backlight\0")) ==
              sys::Uevent{"change", "backlight", "intel_backlight"});
static_assert(!sys::parse_uevent(bytes("libudev\0\xfe\xed\xca\xfe")));
static_assert(!sys::parse_uevent("") && !sys::parse_uevent("no at sign") && !sys::parse_uevent(bytes("add@/x\0ACTION=add\0")));

}  // namespace
