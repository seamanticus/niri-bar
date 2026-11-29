#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "net/netlink.hpp"
#include "net/state.hpp"

// The network module's two netlink conversations, sans-I/O like the pulse and Wayland
// clients: rtnetlink (dumps one at a time, then events) and nl80211 (find the family, then a
// GET_SCAN dump per refresh). Bytes in, requests out.
namespace nbar::net {

class Client {
 public:
  constexpr explicit Client(std::optional<std::string> want) { s_.want = std::move(want); }

  [[nodiscard]] constexpr const State& state() const { return s_; }
  [[nodiscard]] constexpr State& state() { return s_; }

  // rtnetlink: the initial dumps. Routes only when following the default route.
  [[nodiscard]] constexpr std::vector<std::uint8_t> start_rt() {
    if (!s_.want) queue(Dump::route);
    queue(Dump::link), queue(Dump::addr);
    return next_dump();
  }

  // One datagram from the rtnetlink socket; returns the next request to send, if any.
  [[nodiscard]] constexpr std::vector<std::uint8_t> receive_rt(Bytes dgram) {
    bool finished = false;
    for (const auto& h : split(dgram)) {
      if (h.seq == rt_seq_) rt_idle_ = 0;
      if (h.type == nl::done || h.type == nl::error) {
        if (h.seq == rt_seq_ && dumping_) finished = true;
        continue;
      }
      switch (apply_rt(s_, h)) {
        case Followup::none: break;
        case Followup::dump_routes:
          queue(Dump::route), queue(Dump::link), queue(Dump::addr);
          break;
        case Followup::dump_all:
          if (!s_.want && (h.flags & nl::f_dump_intr)) queue(Dump::route);
          queue(Dump::link), queue(Dump::addr);
          break;
      }
    }
    if (finished) dumping_.reset();
    return dumping_ ? std::vector<std::uint8_t>{} : next_dump();
  }

  // The socket overran (ENOBUFS): events were dropped, so everything is dumped afresh. Dump
  // replies themselves are built as we read and are not lost this way.
  [[nodiscard]] constexpr std::vector<std::uint8_t> lost_rt() {
    if (!s_.want) queue(Dump::route);
    queue(Dump::link), queue(Dump::addr);
    return dumping_ ? std::vector<std::uint8_t>{} : next_dump();
  }

  // Once per sample: a dump or scan unanswered for two samples is given up and asked again,
  // so one reply that never comes cannot freeze the module.
  [[nodiscard]] constexpr std::vector<std::uint8_t> tick_rt() {
    if (!dumping_ || ++rt_idle_ < 2) return {};
    rt_idle_ = 0;
    queued_.insert(queued_.begin(), *dumping_);
    dumping_.reset();
    return next_dump();
  }

  // nl80211: CTRL_CMD_GETFAMILY for "nl80211".
  [[nodiscard]] constexpr std::vector<std::uint8_t> start_genl() {
    return Message{nl::genl_ctrl, nl::f_request, ++genl_seq_}
        .raw({nl::ctrl_getfamily, 1, 0, 0})
        .attr_string(nl::ctrl_family_name, "nl80211")
        .bytes();
  }

  // A scan-results dump for the followed interface; empty while the family is unknown, a scan
  // is in flight, or there is no interface.
  [[nodiscard]] constexpr std::vector<std::uint8_t> scan() {
    if (scanning_ && ++scan_idle_ >= 2) scanning_ = false;  // its replies are given up on (see tick_rt)
    if (!family_ || scanning_ || s_.ifindex < 0 || !s_.carrier) return {};
    scanning_ = true, scan_idle_ = 0, found_.reset();
    return Message{*family_, static_cast<std::uint16_t>(nl::f_request | nl::f_dump), ++genl_seq_}
        .raw({nl::nl80211_get_scan, 0, 0, 0})
        .attr_u32(nl::nl80211_ifindex, static_cast<std::uint32_t>(s_.ifindex))
        .bytes();
  }

  constexpr void receive_genl(Bytes dgram) {
    for (const auto& h : split(dgram)) {
      if (h.type == nl::genl_ctrl) {
        const auto a = attrs(h.payload, 4);
        if (const auto id = find(a, nl::ctrl_family_id); id && id->value.size() >= 2) family_ = le16(id->value, 0);
        continue;
      }
      if (h.seq != genl_seq_ || !scanning_) continue;
      if (h.type == nl::done || h.type == nl::error) {
        // An error (not wireless, interface gone) is no wifi, not a failure.
        scanning_ = false;
        if (found_ != s_.wifi) s_.wifi = std::move(found_), s_.changed = true;
        found_.reset();
        continue;
      }
      if (family_ && h.type == *family_)
        if (auto w = associated_bss(h)) found_ = std::move(w);
    }
  }

  [[nodiscard]] constexpr bool family_known() const { return family_.has_value(); }

 private:
  enum class Dump : std::uint8_t { route, link, addr };

  constexpr void queue(Dump d) {
    if (dumping_ == d) return;  // one in flight already answers it... unless it was interrupted
    for (const auto q : queued_)
      if (q == d) return;
    queued_.push_back(d);
  }

  constexpr std::vector<std::uint8_t> next_dump() {
    if (queued_.empty()) return {};
    const Dump d = queued_.front();
    queued_.erase(queued_.begin());
    dumping_ = d;
    const auto flags = static_cast<std::uint16_t>(nl::f_request | nl::f_dump);
    switch (d) {
      case Dump::route:
        return Message{nl::rtm_getroute, flags, ++rt_seq_}.raw({0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}).bytes();
      case Dump::link:
        return Message{nl::rtm_getlink, flags, ++rt_seq_}.raw({0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}).bytes();
      case Dump::addr:
        return Message{nl::rtm_getaddr, flags, ++rt_seq_}.raw({0, 0, 0, 0, 0, 0, 0, 0}).bytes();
    }
    return {};
  }

  State s_;
  std::uint32_t rt_seq_ = 0, genl_seq_ = 0;
  std::int32_t rt_idle_ = 0, scan_idle_ = 0;  // samples since the dump or scan in flight last answered
  std::optional<Dump> dumping_;
  std::vector<Dump> queued_;
  std::optional<std::uint16_t> family_;
  bool scanning_ = false;
  std::optional<Wifi> found_;
};

}  // namespace nbar::net
