#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "config/json.hpp"
#include "format.hpp"
#include "modules/modules.hpp"
#include "modules/power.hpp"
#include "net/state.hpp"

// The network module: its config section and what it shows, as Waybar's network.cpp does.
namespace nbar::modules {

enum class Family : std::uint8_t { ipv4, ipv6, ipv4_6 };

struct NetworkConfig : LabelKeys {
  std::optional<std::int32_t> interval;
  std::optional<std::string> interface;  // a name or wildcard; unset: the default route's
  std::optional<Family> family;
  json::Value states;
};

inline constexpr std::array<std::string_view, 27> network_fields{
    "",                    "ifname",            "essid",               "bssid",                "signaldBm",
    "signalStrength",      "signalStrengthApp", "frequency",           "ipaddr",               "gwaddr",
    "netmask",             "netmask6",          "cidr",                "cidr6",                "icon",
    "linkSpeed",           "bandwidthDownBits", "bandwidthUpBits",     "bandwidthTotalBits",   "bandwidthDownOctets",
    "bandwidthUpOctets",   "bandwidthTotalOctets", "bandwidthDownBytes", "bandwidthUpBytes",    "bandwidthTotalBytes",
    "bandwidthDownBytesCompact", "bandwidthUpBytesCompact"};

// Waybar's pow_format with no spec: the value scaled by powers of 1000 (k, M, G, T, P), one
// decimal (none below min_pow, none when skip_decimal and it divides evenly), then the unit.
// Rounding is half away from zero on the exact quotient; fmt rounds the nearest double,
// which differs only on exact ties.
[[nodiscard]] constexpr std::string pow_text(std::uint64_t value, std::string_view unit, bool skip_decimal = false,
                                             int min_pow = 0) {
  constexpr std::string_view prefixes[] = {"", "k", "M", "G", "T", "P"};
  int pow = 0;
  std::uint64_t div = 1;
  while (pow < 5 && value / div >= 1000) div *= 1000, ++pow;
  int precision = skip_decimal && value % div == 0 ? 0 : 1;
  if (pow < min_pow) precision = 0;
  const auto scaled = precision ? (value * 10 + div / 2) / div : (value + div / 2) / div;
  const auto whole = precision ? scaled / 10 : scaled;
  std::string s;
  for (auto w = whole;; w /= 10) {
    s.insert(s.begin(), static_cast<char>('0' + w % 10));
    if (w < 10) break;
  }
  if (precision) s += "." + std::string(1, static_cast<char>('0' + scaled % 10));
  return s + std::string{prefixes[pow]} + std::string{unit};
}

[[nodiscard]] constexpr std::string_view signal_label(std::int32_t dbm) {
  if (dbm >= -50) return "Great Connectivity";
  if (dbm >= -60) return "Good Connectivity";
  if (dbm >= -67) return "Streaming";
  if (dbm >= -70) return "Web Surfing";
  if (dbm >= -80) return "Basic Connectivity";
  return "Poor Connectivity";
}

// Bytes moved in the last sample and the milliseconds it took.
struct Traffic {
  std::uint64_t down = 0, up = 0;
  std::uint64_t ms = 0;
};

// Per second, truncated, as Waybar's integer pow_format argument truncates.
[[nodiscard]] constexpr std::uint64_t per_second(std::uint64_t bytes, std::uint64_t ms) {
  return ms == 0 ? 0 : bytes * 1000 / ms;
}

[[nodiscard]] constexpr std::string network_text(const net::State& s, const Traffic& t, std::uint32_t link_speed_mbps,
                                                 const NetworkConfig& cfg, const json::Value& section, bool tooltip = false) {
  const std::string status{s.status()};
  const auto& w = s.wifi.value_or(net::Wifi{});
  const auto threshold = state_of(cfg.states, w.strength, false);
  const auto label_format = pick_format(section, status, threshold, cfg.format.value_or("{ifname}"));
  // Waybar's tooltip: tooltip-format-<status>, tooltip-format, else the label's own format.
  const auto chosen = tooltip ? pick_format(section, status, "", tooltip_base(section, label_format), "tooltip-format")
                              : label_format;
  const auto tpl = format::Template::parse(chosen);
  if (!tpl || chosen.empty()) return {};
  const auto family = cfg.family.value_or(Family::ipv4);
  const auto num = [](std::int64_t v) { return *json::Number::make(v, 0); };
  const auto down = per_second(t.down, t.ms), up = per_second(t.up, t.ms);
  return (tpl->render(
      [&](std::string_view f) -> format::Arg {
        if (f == "essid") return markup::escape(w.essid);
        if (f == "bssid") return w.bssid;
        if (f == "signaldBm") return num(w.dbm);
        if (f == "signalStrength") return num(w.strength);
        if (f == "signalStrengthApp") return s.wifi ? std::string{signal_label(w.dbm)} : std::string{};
        if (f == "frequency") return format::fixed(*json::Number::make(w.frequency_mhz, -3), 1);
        if (f == "ipaddr") {
          if (family == Family::ipv6) return s.v6.ip;
          if (family == Family::ipv4_6) return s.v4.ip + "\n" + s.v6.ip;
          return s.v4.ip;
        }
        if (f == "gwaddr") return s.gateway;
        if (f == "netmask") return s.v4.netmask;
        if (f == "netmask6") return s.v6.netmask;
        if (f == "cidr") return num(s.v4.cidr);
        if (f == "cidr6") return num(s.v6.cidr);
        if (f == "icon") return icon(cfg.format_icons, w.strength, {status});
        if (f == "linkSpeed") return pow_text(std::uint64_t{link_speed_mbps} * 1'000'000, "b/s", true);
        if (f == "bandwidthDownBits") return pow_text(per_second(t.down * 8, t.ms), "b/s");
        if (f == "bandwidthUpBits") return pow_text(per_second(t.up * 8, t.ms), "b/s");
        if (f == "bandwidthTotalBits") return pow_text(per_second((t.down + t.up) * 8, t.ms), "b/s");
        if (f == "bandwidthDownOctets") return pow_text(down, "o/s");
        if (f == "bandwidthUpOctets") return pow_text(up, "o/s");
        if (f == "bandwidthTotalOctets") return pow_text(per_second(t.down + t.up, t.ms), "o/s");
        if (f == "bandwidthDownBytes") return pow_text(down, "B/s");
        if (f == "bandwidthUpBytes") return pow_text(up, "B/s");
        if (f == "bandwidthTotalBytes") return pow_text(per_second(t.down + t.up, t.ms), "B/s");
        if (f == "bandwidthDownBytesCompact") return pow_text(down, "B", false, 2);
        if (f == "bandwidthUpBytesCompact") return pow_text(up, "B", false, 2);
        return s.ifname;  // {} and {ifname}
      },
      [](const std::string&) { return std::string{}; }));
}

// The label's classes: the status (wifi, ethernet, linked, disconnected) and the signal state.
[[nodiscard]] constexpr std::vector<std::string> network_classes(const net::State& s, const NetworkConfig& cfg) {
  std::vector<std::string> out{std::string{s.status()}};
  if (auto t = state_of(cfg.states, s.wifi ? s.wifi->strength : 0, false); !t.empty()) out.push_back(std::move(t));
  return out;
}

}  // namespace nbar::modules
