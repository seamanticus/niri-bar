// Compile-time checks of the network module: netlink framing, rtnetlink state (links,
// addresses, default routes), nl80211 scan results, /proc/net/dev and what the module shows.
// Messages are built by a little encoder written apart from net::Message, in the layouts of
// <linux/rtnetlink.h> and <linux/nl80211.h>.

#include <array>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "config/json.hpp"
#include "modules/network.hpp"
#include "net/client.hpp"
#include "net/netlink.hpp"
#include "net/state.hpp"

namespace {

using namespace nbar;
using Bytes = std::vector<std::uint8_t>;

struct Kernel {
  Bytes b;
  constexpr Kernel& u8(std::uint8_t v) { return b.push_back(v), *this; }
  constexpr Kernel& u16(std::uint16_t v) { return u8(static_cast<std::uint8_t>(v)).u8(static_cast<std::uint8_t>(v >> 8)); }
  constexpr Kernel& u32(std::uint32_t v) { return u16(static_cast<std::uint16_t>(v)).u16(static_cast<std::uint16_t>(v >> 16)); }
  constexpr Kernel& pad() {
    while (b.size() % 4) b.push_back(0);
    return *this;
  }
  constexpr Kernel& attr(std::uint16_t type, const Bytes& value) {
    u16(static_cast<std::uint16_t>(4 + value.size())).u16(type);
    b.insert(b.end(), value.begin(), value.end());
    return pad();
  }
  constexpr Kernel& attr32(std::uint16_t type, std::uint32_t v) { return attr(type, Kernel{}.u32(v).b); }
  constexpr Kernel& attr_str(std::uint16_t type, std::string_view s) {
    Bytes v(s.begin(), s.end());
    v.push_back(0);
    return attr(type, v);
  }
  // Wraps the payload so far in a netlink header.
  [[nodiscard]] constexpr Bytes msg(std::uint16_t type, std::uint16_t flags = 0, std::uint32_t seq = 0) const {
    Kernel h;
    h.u32(static_cast<std::uint32_t>(16 + b.size())).u16(type).u16(flags).u32(seq).u32(0);
    h.b.insert(h.b.end(), b.begin(), b.end());
    return h.pad().b;
  }
};

constexpr Bytes cat(std::initializer_list<Bytes> parts) {
  Bytes out;
  for (const auto& p : parts) out.insert(out.end(), p.begin(), p.end());
  return out;
}

// RTM_NEWLINK: ifinfomsg {family, pad, type, index, flags, change}, IFLA_IFNAME, IFLA_CARRIER.
constexpr Bytes link(std::int32_t index, std::string_view name, std::uint32_t flags, bool carrier, std::uint16_t type = 16) {
  return Kernel{}.u8(0).u8(0).u16(1).u32(static_cast<std::uint32_t>(index)).u32(flags).u32(0)
      .attr_str(3, name).attr(33, {static_cast<std::uint8_t>(carrier)}).msg(type);
}
// RTM_NEWADDR: ifaddrmsg {family, prefixlen, flags, scope, index}, IFA_ADDRESS.
constexpr Bytes addr(std::int32_t index, std::uint8_t family, std::uint8_t prefix, std::uint8_t scope, Bytes ip,
                     std::uint16_t type = 20) {
  return Kernel{}.u8(family).u8(prefix).u8(0).u8(scope).u32(static_cast<std::uint32_t>(index)).attr(1, ip).msg(type);
}
// RTM_NEWROUTE: rtmsg {family, dst_len, src_len, tos, table, protocol, scope, type, flags}.
constexpr Bytes route(std::int32_t oif, Bytes gateway, std::uint32_t metric, std::uint8_t table = 254,
                      std::uint8_t dst_len = 0, std::uint16_t type = 24) {
  return Kernel{}.u8(gateway.size() == 4 ? 2 : 10).u8(dst_len).u8(0).u8(0).u8(table).u8(3).u8(0).u8(1).u32(0)
      .attr32(15, table).attr(5, gateway).attr32(4, static_cast<std::uint32_t>(oif)).attr32(6, metric).msg(type);
}
constexpr std::uint32_t up_running = 0x1 | 0x40;

constexpr net::State fed(std::initializer_list<Bytes> msgs, std::optional<std::string> want = std::nullopt) {
  net::State s;
  s.want = std::move(want);
  for (const auto& m : msgs)
    for (const auto& h : net::split(m)) (void)net::apply_rt(s, h);  // m outlives its views
  return s;
}

// evidence: witnesses (following the default route: lowest metric wins; links and addresses of others ignored)
constexpr bool follows_route() {
  const auto s = fed({route(3, {192, 168, 1, 1}, 600), route(2, {10, 0, 0, 1}, 100), route(4, {10, 9, 9, 9}, 50, 200),
                      route(5, {1, 1, 1, 1}, 10, 254, 24), link(2, "enp1s0", up_running, true), link(3, "wlan0", up_running, true),
                      addr(2, 2, 24, 0, {10, 0, 0, 7}), addr(3, 2, 24, 0, {192, 168, 1, 50})});
  return s.ifindex == 2 && s.ifname == "enp1s0" && s.gateway == "10.0.0.1" && s.route_priority == 100 && s.carrier &&
         s.v4 == net::Address{"10.0.0.7", "255.255.255.0", 24} && s.status() == "ethernet";
}
static_assert(follows_route());

// evidence: witnesses (a later route with a higher metric does not take over)
constexpr bool keeps_best_route() {
  const auto s = fed({route(2, {10, 0, 0, 1}, 100), route(3, {192, 168, 1, 1}, 600), link(2, "eth0", up_running, true)});
  return s.ifindex == 2 && s.gateway == "10.0.0.1" && s.route_priority == 100;
}
static_assert(keeps_best_route());

// evidence: witnesses (link-local and host scope addresses ignored; IPv6 text; deleting an address)
constexpr bool addresses() {
  const Bytes v6{0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
  const Bytes ll{0xfe, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2};
  const auto s = fed({route(2, {10, 0, 0, 1}, 0), link(2, "eth0", up_running, true), addr(2, 10, 64, 253, ll),
                      addr(2, 10, 64, 0, v6), addr(2, 2, 8, 254, {127, 0, 0, 1})});
  const auto gone = fed({route(2, {10, 0, 0, 1}, 0), link(2, "eth0", up_running, true), addr(2, 10, 64, 0, v6),
                         addr(2, 10, 64, 0, v6, 21)});
  return s.v6 == net::Address{"2001:db8::1", "ffff:ffff:ffff:ffff::", 64} && s.v4.ip.empty() && s.status() == "ethernet" &&
         gone.v6.ip.empty() && gone.status() == "linked";
}
static_assert(addresses());

// evidence: witnesses (carrier lost, link down, route removed: disconnected; a dump is asked for again)
constexpr bool disconnects() {
  const auto no_carrier = fed({route(2, {10, 0, 0, 1}, 0), link(2, "eth0", up_running, false)});
  net::State s = fed({route(2, {10, 0, 0, 1}, 0), link(2, "eth0", up_running, true)});
  const auto down_msg = link(2, "eth0", 0, false);
  const auto down = net::apply_rt(s, net::split(down_msg)[0]);
  net::State r = fed({route(2, {10, 0, 0, 1}, 0), link(2, "eth0", up_running, true)});
  const auto removed_msg = route(2, {10, 0, 0, 1}, 0, 254, 0, 25);
  const auto removed = net::apply_rt(r, net::split(removed_msg)[0]);
  return no_carrier.status() == "disconnected" && s.ifindex == -1 && down == net::Followup::dump_routes &&
         r.status() == "disconnected" && removed == net::Followup::dump_routes;
}
static_assert(disconnects());

// evidence: witnesses (a configured "interface" wildcard picks the link; routes are then ignored)
constexpr bool wanted() {
  const auto s = fed({route(2, {10, 0, 0, 1}, 0), link(2, "eth0", up_running, true), link(3, "wlan0", up_running, true)}, "wl*");
  return s.ifindex == 3 && s.ifname == "wlan0" && s.gateway.empty() && net::wildcard("en?1s*", "enp1s0") &&
         !net::wildcard("en?1s*", "eth0") && !net::wildcard("en?s*", "enp1s0") && net::wildcard("*", "") && !net::wildcard("a", "");
}
static_assert(wanted());

// nl80211 BSS: genlmsghdr then NL80211_ATTR_BSS nested {BSSID, FREQUENCY, IES, SIGNAL_MBM, STATUS}.
constexpr Bytes bss(std::string_view ssid, std::int32_t mbm, std::uint32_t status, std::uint16_t family = 28) {
  Bytes ies{0, static_cast<std::uint8_t>(ssid.size())};
  ies.insert(ies.end(), ssid.begin(), ssid.end());
  ies.insert(ies.end(), {1, 2, 0x82, 0x84});  // a rates element after the SSID
  const auto nested = Kernel{}.attr(1, {0xa, 0x1b, 0x2c, 0x0d, 0xe, 0xff}).attr32(2, 5180).attr(6, ies)
                          .attr32(7, static_cast<std::uint32_t>(mbm)).attr32(9, status).b;
  return Kernel{}.u8(32).u8(1).u16(0).attr(47, nested).msg(family, 2, 2);
}

// evidence: witnesses (the associated BSS: SSID from the IEs, Waybar's signal percent, BSSID hex unpadded)
constexpr bool scanned() {
  const auto home = bss("home\nnet", -5600, 1), neighbour = bss("neighbour", -4000, 99);
  const auto w = net::associated_bss(net::split(home)[0]);
  const auto other = net::associated_bss(net::split(neighbour)[0]);
  return w && w->essid == "home net" && w->dbm == -56 && w->strength == 64 && w->frequency_mhz == 5180 &&
         w->bssid == "a:1b:2c:d:e:ff" && !other;
}
static_assert(scanned());
// evidence: exhaustive over the clamp range (dBm -90..-20 -> 30..100 %; beyond it, the ends)
consteval bool signal_scale() {
  for (std::int32_t d = -90; d <= -20; ++d)
    if (net::signal_percent(d) != 100 - 70 * (-20 - d) / 70) return false;
  return net::signal_percent(-120) == 30 && net::signal_percent(0) == 100;
}
static_assert(signal_scale());

// evidence: witnesses (the client: dumps one at a time; family lookup; a scan's result replaces the last)
constexpr bool client() {
  net::Client c{std::nullopt};
  const auto first_req = c.start_rt();
  const auto first = net::split(first_req);
  if (first.size() != 1 || first[0].type != 26) return false;  // RTM_GETROUTE first
  auto reply = c.receive_rt(cat({route(3, {192, 168, 1, 1}, 600),
                                           Kernel{}.u32(0).msg(3, 2, 1)}));
  auto next = net::split(reply);
  if (next.size() != 1 || next[0].type != 18) return false;  // then RTM_GETLINK
  reply = c.receive_rt(cat({link(3, "wlan0", up_running, true), Kernel{}.u32(0).msg(3, 2, 2)}));
  next = net::split(reply);
  if (next.size() != 1 || next[0].type != 22) return false;  // then RTM_GETADDR
  if (!c.receive_rt(cat({addr(3, 2, 24, 0, {192, 168, 1, 50}), Kernel{}.u32(0).msg(3, 2, 3)})).empty()) return false;
  if (!c.scan().empty()) return false;  // family not known yet
  const auto getfamily_req = c.start_genl();
  const auto getfamily = net::split(getfamily_req);
  if (getfamily.size() != 1 || getfamily[0].type != 16) return false;
  c.receive_genl(Kernel{}.u8(1).u8(1).u16(0).attr(1, Kernel{}.u16(28).b).attr_str(2, "nl80211").msg(16, 0, 1));
  const auto scan_req = c.scan();
  const auto req = net::split(scan_req);
  if (req.size() != 1 || req[0].type != 28 || !(req[0].flags & 0x300) || !c.scan().empty()) return false;
  c.receive_genl(cat({bss("other", -8000, 99), bss("home", -4500, 1), Kernel{}.u32(0).msg(3, 2, 2)}));
  if (!c.state().wifi || c.state().wifi->essid != "home" || c.state().status() != "wifi") return false;
  (void)c.scan();
  c.receive_genl(Kernel{}.u32(0).msg(3, 2, 3));  // disassociated: no BSS in the dump
  return !c.state().wifi && c.state().status() == "ethernet";
}
static_assert(client());

// evidence: witnesses (a dump whose NLMSG_DONE never comes is asked again after two samples; so is a
// scan; an overrun queues every dump again; an answered dump resets the watchdog)
constexpr bool lost_replies() {
  net::Client c{std::nullopt};
  (void)c.start_rt();                                              // route dump, seq 1, never answered
  if (!c.tick_rt().empty()) return false;                          // one sample: still waiting
  const auto again = net::split(c.tick_rt());                      // two: asked again
  if (again.size() != 1 || again[0].type != 26 || again[0].seq != 2) return false;
  if (!c.tick_rt().empty()) return false;                          // one sample into the retried dump
  (void)c.receive_rt(Kernel{}.msg(1, 2, 2));                       // part of its reply arrives (no DONE yet)
  if (!c.tick_rt().empty()) return false;                          // so the next sample does not give up
  (void)c.receive_rt(cat({route(3, {192, 168, 1, 1}, 600), Kernel{}.u32(0).msg(3, 2, 2)}));  // answered: link dump next
  if (!c.tick_rt().empty()) return false;
  (void)c.receive_rt(Kernel{}.u32(0).msg(3, 2, 3));                // link done; addr next (seq 4)
  (void)c.receive_rt(Kernel{}.u32(0).msg(3, 2, 4));                // addr done: idle
  if (!c.tick_rt().empty() || !c.tick_rt().empty()) return false;  // nothing in flight, nothing to retry
  const auto redump = net::split(c.lost_rt());
  if (redump.size() != 1 || redump[0].type != 26) return false;    // overrun: everything again, routes first

  net::Client w{std::nullopt};
  (void)w.start_rt();
  (void)w.receive_rt(cat({route(3, {192, 168, 1, 1}, 600), Kernel{}.u32(0).msg(3, 2, 1)}));
  (void)w.receive_rt(cat({link(3, "wlan0", up_running, true), Kernel{}.u32(0).msg(3, 2, 2)}));
  (void)w.receive_rt(Kernel{}.u32(0).msg(3, 2, 3));
  w.receive_genl(Kernel{}.u8(1).u8(1).u16(0).attr(1, Kernel{}.u16(28).b).attr_str(2, "nl80211").msg(16, 0, 1));
  if (w.scan().empty()) return false;   // scan 1 in flight, its reply lost
  if (!w.scan().empty()) return false;  // next sample: still waiting
  return !w.scan().empty();             // the one after: asked again
}
static_assert(lost_replies());

// evidence: witnesses (/proc/net/dev: received and transmitted bytes of one interface)
constexpr std::string_view netdev =
    "Inter-|   Receive                                                |  Transmit\n"
    " face |bytes    packets errs drop fifo frame compressed multicast|bytes    packets errs drop fifo colls carrier compressed\n"
    "    lo:  123456     100    0    0    0     0          0         0   123456     100    0    0    0     0       0          0\n"
    " wlan0: 9876543   12000    0    0    0     0          0        12  1234567    8000    0    0    0     0       0          0\n";
static_assert(net::dev_bytes(netdev, "wlan0") == std::pair<std::uint64_t, std::uint64_t>{9876543, 1234567});
static_assert(!net::dev_bytes(netdev, "eth0") && !net::dev_bytes(netdev, "face"));

// evidence: witnesses (Waybar's pow_format: scaling, one decimal, rounding, min power, skip decimal)
static_assert(modules::pow_text(0, "B/s") == "0.0B/s" && modules::pow_text(999, "B/s") == "999.0B/s");
static_assert(modules::pow_text(1000, "B/s") == "1.0kB/s" && modules::pow_text(1250, "B/s") == "1.3kB/s");
static_assert(modules::pow_text(1'234'567, "b/s") == "1.2Mb/s" && modules::pow_text(999'960, "B/s") == "1000.0kB/s");
static_assert(modules::pow_text(500, "B", false, 2) == "500B" && modules::pow_text(2'500'000, "B", false, 2) == "2.5MB");
static_assert(modules::pow_text(1'000'000'000, "b/s", true) == "1Gb/s" && modules::pow_text(2'500'000'000, "b/s", true) == "2.5Gb/s");

// evidence: witnesses (the real config's formats per status, {bandwidthDownBytes} over a 5 s sample)
constexpr std::string shown(std::string_view status) {
  const auto section = *json::parse(R"j({"format": " {ifname} ", "format-wifi": "{signalStrength} ({bandwidthDownBytes})",
                                        "format-ethernet": " ({bandwidthDownBytes})", "format-disconnected": " offline "})j");
  modules::NetworkConfig cfg;
  cfg.format = " {ifname} ";
  net::State s = fed({route(3, {192, 168, 1, 1}, 600), link(3, "wlan0", up_running, status != "disconnected"),
                      addr(3, 2, 24, 0, {192, 168, 1, 50})});
  if (status == "wifi") s.wifi = net::Wifi{"home", "", -45, 75, 5180};
  return modules::network_text(s, {6'250'000, 50'000, 5000}, 0, cfg, section);
}
static_assert(shown("wifi") == "75 (1.3MB/s)" && shown("ethernet") == " (1.3MB/s)" && shown("disconnected") == " offline ");
static_assert(modules::signal_label(-50) == "Great Connectivity" && modules::signal_label(-81) == "Poor Connectivity");

// evidence: witnesses (netlink framing: lengths, padding, a truncated message ends the walk)
constexpr bool framing() {
  const auto m = net::Message{18, 0x301, 7}.attr_string(3, "ab").bytes();
  const auto joined = cat({m, Bytes{0xff, 0, 0, 0}});
  const auto parts = net::split(joined);
  return m.size() == 16 + 8 && m[0] == 24 && parts.size() == 1 && parts[0].type == 18 && parts[0].seq == 7 &&
         net::str(net::find(net::attrs(parts[0].payload), 3)) == "ab" && net::split(Bytes{8, 0, 0, 0}).empty();
}
static_assert(framing());

// evidence: witnesses (the real config's tooltips: tooltip-format-<status>, then tooltip-format)
constexpr std::string tip(std::string_view status) {
  const auto section = *json::parse(R"j({"format": " {ifname} ", "tooltip-format": "{ifname}",
                                        "tooltip-format-wifi": "{essid} ({signalStrength}%) ",
                                        "tooltip-format-disconnected": "Disconnected"})j");
  modules::NetworkConfig cfg;
  cfg.format = " {ifname} ";
  net::State s = fed({route(3, {192, 168, 1, 1}, 600), link(3, "wlan0", up_running, status != "disconnected"),
                      addr(3, 2, 24, 0, {192, 168, 1, 50})});
  if (status == "wifi") s.wifi = net::Wifi{"home", "", -45, 75, 5180};
  return modules::network_text(s, {}, 0, cfg, section, true);
}
static_assert(tip("wifi") == "home (75%) " && tip("ethernet") == "wlan0" && tip("disconnected") == "Disconnected");

}  // namespace
