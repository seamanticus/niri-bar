#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "net/netlink.hpp"

// The network module's state, fed by rtnetlink (links, addresses, the main table's default
// routes) and nl80211 (the associated BSS), as Waybar's network.cpp keeps it. No I/O here.
namespace nbar::net {

// Waybar's wildcardMatch: '*' any run, '?' one character.
[[nodiscard]] constexpr bool wildcard(std::string_view pattern, std::string_view text) {
  std::size_t p = 0, t = 0;
  std::optional<std::size_t> star_p, star_t;
  while (t < text.size()) {
    if (p < pattern.size() && pattern[p] == '*') star_p = p++, star_t = t;
    else if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == text[t])) ++p, ++t;
    else if (star_p) p = *star_p + 1, t = ++*star_t;
    else return false;
  }
  while (p < pattern.size() && pattern[p] == '*') ++p;
  return p == pattern.size();
}

[[nodiscard]] constexpr std::string ipv4_text(Bytes a) {
  std::string s;
  for (std::size_t i = 0; i < 4 && i < a.size(); ++i) {
    if (i) s.push_back('.');
    const unsigned v = a[i];
    if (v >= 100) s.push_back(static_cast<char>('0' + v / 100));
    if (v >= 10) s.push_back(static_cast<char>('0' + v / 10 % 10));
    s.push_back(static_cast<char>('0' + v % 10));
  }
  return s;
}

// RFC 5952: lowercase hex groups, the longest run of two or more zero groups as "::".
[[nodiscard]] constexpr std::string ipv6_text(Bytes a) {
  if (a.size() < 16) return {};
  std::array<std::uint16_t, 8> g{};
  for (std::size_t i = 0; i < 8; ++i) g[i] = static_cast<std::uint16_t>(a[2 * i] << 8 | a[2 * i + 1]);
  std::size_t best = 8, best_len = 0;
  for (std::size_t i = 0; i < 8;) {
    if (g[i] != 0) { ++i; continue; }
    std::size_t j = i;
    while (j < 8 && g[j] == 0) ++j;
    if (j - i > best_len && j - i >= 2) best = i, best_len = j - i;
    i = j;
  }
  constexpr std::string_view hex = "0123456789abcdef";
  const auto group = [&](std::uint16_t v) {
    std::string s;
    bool started = false;
    for (int shift = 12; shift >= 0; shift -= 4) {
      const auto d = (v >> shift) & 0xF;
      if (d || started || shift == 0) s.push_back(hex[static_cast<std::size_t>(d)]), started = true;
    }
    return s;
  };
  std::string s;
  for (std::size_t i = 0; i < 8; ++i) {
    if (i == best) {
      s += "::";
      i += best_len - 1;
      continue;
    }
    if (!s.empty() && !s.ends_with(':')) s.push_back(':');
    s += group(g[i]);
  }
  return s;
}

[[nodiscard]] constexpr std::string netmask_text(std::uint8_t prefix, bool v6) {
  std::array<std::uint8_t, 16> m{};
  for (std::size_t i = 0; i < (v6 ? 16u : 4u); ++i) {
    const int bits = std::clamp(static_cast<int>(prefix) - static_cast<int>(8 * i), 0, 8);
    m[i] = static_cast<std::uint8_t>(0xFF00 >> bits);
  }
  return v6 ? ipv6_text(m) : ipv4_text(std::span{m}.first(4));
}

struct Address {
  std::string ip, netmask;
  std::uint8_t cidr = 0;
  friend constexpr bool operator==(const Address&, const Address&) = default;
};

struct Wifi {
  std::string essid, bssid;
  std::int32_t dbm = 0;
  std::int32_t strength = 0;  // percent
  std::uint32_t frequency_mhz = 0;
  friend constexpr bool operator==(const Wifi&, const Wifi&) = default;
};

struct State {
  std::optional<std::string> want;  // the "interface" pattern; unset: follow the default route
  std::int32_t ifindex = -1;
  std::uint32_t route_priority = 0;
  std::string ifname, gateway;
  bool carrier = false, p2p = false;
  Address v4, v6;
  std::optional<Wifi> wifi;  // set while an nl80211 scan reports an associated BSS
  bool changed = false;      // set by apply(); the caller clears it once it has redrawn

  [[nodiscard]] constexpr std::string_view status() const {
    if (ifindex < 0 || !carrier) return "disconnected";
    if (v4.ip.empty() && v6.ip.empty()) return "linked";
    if (!wifi || wifi->essid.empty()) return "ethernet";
    return "wifi";
  }

  constexpr void clear() {
    ifindex = -1, route_priority = 0, carrier = false, p2p = false;
    ifname.clear(), gateway.clear(), v4 = {}, v6 = {}, wifi.reset();
    changed = true;
  }
};

// nmcli's dBm to percent, as Waybar computes it: -90 is 30 %, -20 is 100 %, linear between,
// truncated. Exact integers here; Waybar's float arithmetic gives 63 instead of 64 at -56 dBm.
[[nodiscard]] constexpr std::int32_t signal_percent(std::int32_t dbm) {
  return 120 + std::clamp(dbm, -90, -20);
}

// One rtnetlink message (a dump reply or an event). Returns whether the caller should ask
// for a new dump: the followed interface went away, or a dump was interrupted.
enum class Followup : std::uint8_t { none, dump_routes, dump_all };

[[nodiscard]] constexpr Followup apply_rt(State& s, const Header& h) {
  if (h.flags & nl::f_dump_intr) return Followup::dump_all;
  const auto p = h.payload;
  if (h.type == nl::rtm_newlink || h.type == nl::rtm_dellink) {
    const auto index = std::bit_cast<std::int32_t>(le32(p, 4).value_or(0));
    const auto flags = le32(p, 8).value_or(0);
    const auto a = attrs(p, 16);
    const std::string name = str(find(a, nl::ifla_ifname));
    const auto carrier = find(a, nl::ifla_carrier);
    const bool del = h.type == nl::rtm_dellink;
    if (s.ifindex >= 0 && index != s.ifindex) return Followup::none;
    if (s.ifindex >= 0 && (del || (!(flags & nl::iff_up) && !s.want))) {
      s.clear();
      return s.want ? Followup::none : Followup::dump_routes;
    }
    if (s.ifindex < 0 && s.want && !del && wildcard(*s.want, name)) s.ifindex = index;
    if (index != s.ifindex) return Followup::none;
    if (!name.empty() && name != s.ifname) s.ifname = name, s.changed = true;
    const bool c = carrier && !carrier->value.empty() ? carrier->value[0] != 0 : (flags & nl::iff_running) != 0;
    const bool pp = (flags & nl::iff_pointopoint) != 0;
    if (c != s.carrier || pp != s.p2p) s.carrier = c, s.p2p = pp, s.changed = true;
    if (!s.carrier && (!s.v4.ip.empty() || !s.v6.ip.empty() || s.wifi)) s.v4 = {}, s.v6 = {}, s.wifi.reset(), s.changed = true;
    return Followup::none;
  }
  if (h.type == nl::rtm_newaddr || h.type == nl::rtm_deladdr) {
    if (p.size() < 8) return Followup::none;
    const std::uint8_t family = p[0], prefix = p[1], scope = p[3];
    const auto index = std::bit_cast<std::int32_t>(le32(p, 4).value_or(0));
    if (index != s.ifindex || scope >= nl::rt_scope_link || (family != 2 && family != 10)) return Followup::none;
    const auto a = attrs(p, 8);
    // A point-to-point link's IFA_ADDRESS is the peer: use IFA_LOCAL there, as Waybar does.
    const auto* addr = s.p2p ? find(a, nl::ifa_local) : find(a, nl::ifa_address);
    if (!addr) addr = find(a, nl::ifa_local);
    if (!addr) return Followup::none;
    Address next;
    if (h.type == nl::rtm_newaddr)
      next = {family == 2 ? ipv4_text(addr->value) : ipv6_text(addr->value), netmask_text(prefix, family == 10), prefix};
    auto& slot = family == 2 ? s.v4 : s.v6;
    if (h.type == nl::rtm_deladdr && slot.ip != (family == 2 ? ipv4_text(addr->value) : ipv6_text(addr->value)))
      return Followup::none;
    if (slot != next) slot = std::move(next), s.changed = true;
    return Followup::none;
  }
  if (h.type == nl::rtm_newroute || h.type == nl::rtm_delroute) {
    if (s.want || p.size() < 12) return Followup::none;
    const std::uint8_t family = p[0], dst_len = p[1];
    const auto a = attrs(p, 12);
    const auto table = u32(find(a, nl::rta_table)).value_or(p[4]);
    if (table != nl::rt_table_main || dst_len != 0) return Followup::none;
    const auto* gw = find(a, nl::rta_gateway);
    const auto oif = u32(find(a, nl::rta_oif));
    if (!gw || !oif) return Followup::none;
    const auto index = std::bit_cast<std::int32_t>(*oif);
    const auto priority = u32(find(a, nl::rta_priority)).value_or(0);
    const std::string gateway = family == 2 ? ipv4_text(gw->value) : ipv6_text(gw->value);
    if (h.type == nl::rtm_newroute) {
      // The default route with the lowest metric wins.
      if (s.ifindex < 0 || priority < s.route_priority) {
        if (index != s.ifindex) {
          s.clear();
          s.ifindex = index;
        }
        s.route_priority = priority, s.gateway = gateway, s.changed = true;
        return Followup::dump_all;  // learn the new interface's link and addresses
      }
      return Followup::none;
    }
    if (index == s.ifindex && gateway == s.gateway) {
      s.clear();
      return Followup::dump_routes;
    }
    return Followup::none;
  }
  return Followup::none;
}

// The SSID from a BSS's information elements: element 0. Control characters (a newline in an
// SSID) become spaces, as Waybar's toSingleLine does.
[[nodiscard]] constexpr std::string ssid_of(Bytes ies) {
  std::size_t at = 0;
  while (at + 2 <= ies.size()) {
    const std::size_t len = ies[at + 1];
    if (len > ies.size() - at - 2) return {};
    if (ies[at] == 0) {
      std::string s;
      for (std::size_t i = 0; i < len; ++i) {
        const auto c = static_cast<char>(ies[at + 2 + i]);
        s.push_back(static_cast<unsigned char>(c) < 0x20 ? ' ' : c);
      }
      return s;
    }
    at += 2 + len;
  }
  return {};
}

// One NL80211_CMD_GET_SCAN dump message: the BSS the interface is associated with, if this
// is it. Waybar prints the BSSID's bytes in hex without padding ("a:b:c:...").
[[nodiscard]] constexpr std::optional<Wifi> associated_bss(const Header& h) {
  if (h.payload.size() < 4) return std::nullopt;
  const auto top = attrs(h.payload, 4);  // after genlmsghdr
  const auto* bss = find(top, nl::nl80211_bss);
  if (!bss) return std::nullopt;
  const auto b = attrs(bss->value);
  const auto status = u32(find(b, nl::bss_status));
  if (!status || (*status != nl::bss_associated && *status != nl::bss_ibss_joined && *status != nl::bss_authenticated))
    return std::nullopt;
  Wifi w;
  if (const auto* ies = find(b, nl::bss_ies)) w.essid = ssid_of(ies->value);
  if (const auto mbm = u32(find(b, nl::bss_signal_mbm))) {
    w.dbm = std::clamp(std::bit_cast<std::int32_t>(*mbm) / 100, -90, -20);
    w.strength = signal_percent(w.dbm);
  }
  if (const auto* u = find(b, nl::bss_signal_unspec); u && !u->value.empty()) w.strength = u->value[0];
  w.frequency_mhz = u32(find(b, nl::bss_frequency)).value_or(0);
  if (const auto* m = find(b, nl::bss_bssid); m && m->value.size() == 6) {
    constexpr std::string_view hex = "0123456789abcdef";
    for (std::size_t i = 0; i < 6; ++i) {
      if (i) w.bssid.push_back(':');
      if (m->value[i] >= 16) w.bssid.push_back(hex[m->value[i] >> 4]);
      w.bssid.push_back(hex[m->value[i] & 0xF]);
    }
  }
  return w;
}

// /proc/net/dev: received and transmitted bytes of one interface.
[[nodiscard]] constexpr std::optional<std::pair<std::uint64_t, std::uint64_t>> dev_bytes(std::string_view text,
                                                                                        std::string_view ifname) {
  std::size_t line_no = 0;
  while (!text.empty()) {
    const auto nl_at = text.find('\n');
    auto line = text.substr(0, nl_at);
    text = nl_at == text.npos ? std::string_view{} : text.substr(nl_at + 1);
    if (line_no++ < 2) continue;  // two header lines
    const auto colon = line.find(':');
    if (colon == line.npos) continue;
    auto name = line.substr(0, colon);
    while (!name.empty() && name.front() == ' ') name.remove_prefix(1);
    if (name != ifname) continue;
    std::vector<std::uint64_t> v;
    auto rest = line.substr(colon + 1);
    while (!rest.empty()) {
      while (!rest.empty() && rest.front() == ' ') rest.remove_prefix(1);
      std::uint64_t x = 0;
      const auto [end, ec] = std::from_chars(rest.data(), rest.data() + rest.size(), x);
      if (ec != std::errc{}) break;
      v.push_back(x);
      rest.remove_prefix(static_cast<std::size_t>(end - rest.data()));
    }
    if (v.size() < 9) return std::nullopt;
    return std::pair{v[0], v[8]};
  }
  return std::nullopt;
}

}  // namespace nbar::net
