#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Netlink framing (rtnetlink and generic netlink): a 16-byte header (length, type, flags,
// sequence, port id) then a payload, each padded to 4 bytes; payloads carry attributes
// (rtattr / nlattr: length, type, value, padded to 4). All in host byte order.
namespace nbar::net {

static_assert(std::endian::native == std::endian::little, "the encoders below write host order as little-endian");

using Bytes = std::span<const std::uint8_t>;

namespace nl {
inline constexpr std::uint16_t error = 2, done = 3;
inline constexpr std::uint16_t f_request = 0x1, f_multi = 0x2, f_ack = 0x4, f_dump = 0x300, f_dump_intr = 0x10;
inline constexpr std::uint16_t rtm_newlink = 16, rtm_dellink = 17, rtm_getlink = 18, rtm_newaddr = 20, rtm_deladdr = 21,
                               rtm_getaddr = 22, rtm_newroute = 24, rtm_delroute = 25, rtm_getroute = 26;
inline constexpr std::uint32_t grp_link = 0x1, grp_ipv4_ifaddr = 0x10, grp_ipv6_ifaddr = 0x100, grp_ipv4_route = 0x40,
                               grp_ipv6_route = 0x400;
inline constexpr std::uint16_t genl_ctrl = 16, ctrl_getfamily = 3, ctrl_family_id = 1, ctrl_family_name = 2;
inline constexpr std::uint8_t nl80211_get_scan = 32;
inline constexpr std::uint16_t nl80211_ifindex = 3, nl80211_bss = 47;
inline constexpr std::uint16_t bss_bssid = 1, bss_frequency = 2, bss_ies = 6, bss_signal_mbm = 7, bss_signal_unspec = 8,
                               bss_status = 9;
inline constexpr std::uint32_t bss_authenticated = 0, bss_associated = 1, bss_ibss_joined = 2;
inline constexpr std::uint16_t rta_dst = 1, rta_oif = 4, rta_gateway = 5, rta_priority = 6, rta_table = 15;
inline constexpr std::uint16_t ifla_ifname = 3, ifla_carrier = 33;
inline constexpr std::uint16_t ifa_address = 1, ifa_local = 2;
inline constexpr std::uint32_t iff_up = 0x1, iff_pointopoint = 0x10, iff_running = 0x40;
inline constexpr std::uint8_t rt_table_main = 254, rt_scope_link = 253;
inline constexpr std::uint16_t nla_type_mask = 0x3FFF;  // drops the nested / byte-order flags
inline constexpr std::size_t header = 16;
}  // namespace nl

[[nodiscard]] constexpr std::size_t align4(std::size_t n) { return (n + 3) & ~std::size_t{3}; }

[[nodiscard]] constexpr std::optional<std::uint16_t> le16(Bytes b, std::size_t at) {
  if (at > b.size() || b.size() - at < 2) return std::nullopt;
  return static_cast<std::uint16_t>(b[at] | b[at + 1] << 8);
}
[[nodiscard]] constexpr std::optional<std::uint32_t> le32(Bytes b, std::size_t at) {
  if (at > b.size() || b.size() - at < 4) return std::nullopt;
  return std::uint32_t{b[at]} | std::uint32_t{b[at + 1]} << 8 | std::uint32_t{b[at + 2]} << 16 |
         std::uint32_t{b[at + 3]} << 24;
}

// A request: header, a fixed family header (rtmsg, ifinfomsg, genlmsghdr ...), attributes.
class Message {
 public:
  constexpr Message(std::uint16_t type, std::uint16_t flags, std::uint32_t seq) {
    put16(0), put16(0), put16(type), put16(flags), put32(seq), put32(0);  // length patched in bytes()
  }
  constexpr Message& raw(std::initializer_list<std::uint8_t> b) {
    b_.insert(b_.end(), b.begin(), b.end());
    return *this;
  }
  constexpr Message& attr_u32(std::uint16_t type, std::uint32_t v) {
    put16(8), put16(type), put32(v);
    return *this;
  }
  constexpr Message& attr_string(std::uint16_t type, std::string_view s) {
    const auto len = static_cast<std::uint16_t>(4 + s.size() + 1);
    put16(len), put16(type);
    for (const char c : s) b_.push_back(static_cast<std::uint8_t>(c));
    b_.push_back(0);
    while (b_.size() % 4) b_.push_back(0);
    return *this;
  }
  [[nodiscard]] constexpr std::vector<std::uint8_t> bytes() const {
    auto out = b_;
    const auto n = static_cast<std::uint32_t>(out.size());
    for (int i = 0; i < 4; ++i) out[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(n >> (8 * i));
    return out;
  }

 private:
  constexpr void put16(std::uint16_t v) { b_.push_back(static_cast<std::uint8_t>(v)), b_.push_back(static_cast<std::uint8_t>(v >> 8)); }
  constexpr void put32(std::uint32_t v) { put16(static_cast<std::uint16_t>(v)), put16(static_cast<std::uint16_t>(v >> 16)); }
  std::vector<std::uint8_t> b_;
};

struct Header {
  std::uint16_t type, flags;
  std::uint32_t seq, pid;
  Bytes payload;
};

// The messages in one datagram, in order. A malformed length ends the walk: what came before
// is still returned.
[[nodiscard]] constexpr std::vector<Header> split(Bytes dgram) {
  std::vector<Header> out;
  std::size_t at = 0;
  while (at + nl::header <= dgram.size()) {
    const auto len = le32(dgram, at).value_or(0);
    if (len < nl::header || len > dgram.size() - at) break;
    out.push_back({le16(dgram, at + 4).value_or(0), le16(dgram, at + 6).value_or(0), le32(dgram, at + 8).value_or(0),
                   le32(dgram, at + 12).value_or(0), dgram.subspan(at + nl::header, len - nl::header)});
    at += align4(len);
  }
  return out;
}

// An NLMSG_ERROR payload: the negated errno (0 is an ack).
[[nodiscard]] constexpr std::int32_t error_code(const Header& h) {
  return std::bit_cast<std::int32_t>(le32(h.payload, 0).value_or(0));
}

struct Attr {
  std::uint16_t type;
  Bytes value;
};

// Attributes from `at` to the end of b; a truncated one ends the list.
[[nodiscard]] constexpr std::vector<Attr> attrs(Bytes b, std::size_t at = 0) {
  std::vector<Attr> out;
  while (at + 4 <= b.size()) {
    const auto len = le16(b, at).value_or(0);
    if (len < 4 || len > b.size() - at) break;
    out.push_back({static_cast<std::uint16_t>(le16(b, at + 2).value_or(0) & nl::nla_type_mask), b.subspan(at + 4, len - 4u)});
    at += align4(len);
  }
  return out;
}

[[nodiscard]] constexpr const Attr* find(const std::vector<Attr>& a, std::uint16_t type) {
  for (const auto& x : a)
    if (x.type == type) return &x;
  return nullptr;
}

[[nodiscard]] constexpr std::optional<std::uint32_t> u32(const Attr* a) {
  if (!a || a->value.size() < 4) return std::nullopt;
  return le32(a->value, 0);
}

// A NUL-terminated string attribute, without the NUL.
[[nodiscard]] constexpr std::string str(const Attr* a) {
  if (!a) return {};
  std::string s;
  for (const auto c : a->value) {
    if (c == 0) break;
    s.push_back(static_cast<char>(c));
  }
  return s;
}

}  // namespace nbar::net
