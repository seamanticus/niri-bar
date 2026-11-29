#pragma once

#include <linux/netlink.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "fd.hpp"
#include "modules/network.hpp"
#include "net/client.hpp"
#include "net/netlink.hpp"
#include "net/state.hpp"
#include "file.hpp"
#include "modules/power.hpp"

// The I/O half of the network module: an rtnetlink socket subscribed to link, address and
// route changes, a generic-netlink socket for nl80211, and /proc/net/dev.
namespace nbar::net {

[[nodiscard]] inline Fd netlink_socket(int protocol, std::uint32_t groups) {
  Fd fd{::socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, protocol)};
  if (!fd) return fd;
  sockaddr_nl addr{};
  addr.nl_family = AF_NETLINK;
  addr.nl_groups = groups;
  if (::bind(fd.get(), reinterpret_cast<const sockaddr*>(&addr), sizeof addr) != 0) return Fd{};
  return fd;
}

[[nodiscard]] inline bool send_to_kernel(int fd, const std::vector<std::uint8_t>& msg) {
  if (msg.empty()) return true;
  sockaddr_nl kernel{};
  kernel.nl_family = AF_NETLINK;
  for (;;) {
    const auto n = ::sendto(fd, msg.data(), msg.size(), 0, reinterpret_cast<const sockaddr*>(&kernel), sizeof kernel);
    if (n < 0 && errno == EINTR) continue;
    return n == static_cast<ssize_t>(msg.size());
  }
}

// Every datagram waiting on fd, each passed to f. Large dumps arrive as several datagrams.
// Returns false when the socket overran and the kernel dropped messages (ENOBUFS).
template <class F>
inline bool drain(int fd, F&& f) {
  std::vector<std::uint8_t> buf(64 * 1024);
  for (;;) {
    const auto n = ::recv(fd, buf.data(), buf.size(), MSG_DONTWAIT);
    if (n < 0 && errno == EINTR) continue;
    if (n < 0 && errno == ENOBUFS) return false;
    if (n <= 0) return true;  // EAGAIN
    f(std::span<const std::uint8_t>{buf.data(), static_cast<std::size_t>(n)});
  }
}

struct Live {
  Fd rt, genl;
  Client client;
  std::optional<std::pair<std::uint64_t, std::uint64_t>> last_bytes;
  std::chrono::steady_clock::time_point last_sample;
  modules::Traffic traffic;
  std::uint32_t link_speed = 0;
  std::string sampled_ifname;

  explicit Live(std::optional<std::string> want) : client{std::move(want)} {}

  // Opens both sockets and sends the first requests; false if rtnetlink is unavailable.
  bool open() {
    const std::uint32_t groups = nl::grp_link | nl::grp_ipv4_ifaddr | nl::grp_ipv6_ifaddr | nl::grp_ipv4_route | nl::grp_ipv6_route;
    rt = netlink_socket(NETLINK_ROUTE, groups);
    genl = netlink_socket(NETLINK_GENERIC, 0);
    if (!rt) return false;
    if (genl && !send_to_kernel(genl.get(), client.start_genl())) genl = Fd{};
    return send_to_kernel(rt.get(), client.start_rt());
  }

  void on_rt() {
    if (!drain(rt.get(), [&](std::span<const std::uint8_t> d) { (void)send_to_kernel(rt.get(), client.receive_rt(d)); }))
      (void)send_to_kernel(rt.get(), client.lost_rt());
  }
  void on_genl() {
    (void)drain(genl.get(), [&](std::span<const std::uint8_t> d) { client.receive_genl(d); });  // a lost scan reply: scan() retries
  }

  // The interval's work: a scan request, and the bytes moved since the last sample.
  void sample() {
    if (rt) (void)send_to_kernel(rt.get(), client.tick_rt());
    if (genl) (void)send_to_kernel(genl.get(), client.scan());
    const auto& s = client.state();
    const auto now = std::chrono::steady_clock::now();
    const auto bytes = read_text("/proc/net/dev").and_then([&](const std::string& t) { return dev_bytes(t, s.ifname); });
    if (s.ifname != sampled_ifname) last_bytes.reset(), sampled_ifname = s.ifname;  // a new interface starts from zero
    if (bytes && last_bytes && bytes->first >= last_bytes->first && bytes->second >= last_bytes->second) {
      traffic = {bytes->first - last_bytes->first, bytes->second - last_bytes->second,
                 static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now - last_sample).count())};
    } else {
      traffic = {};
    }
    last_bytes = bytes, last_sample = now;
    // /sys/class/net/<if>/speed is -1 without carrier, and absent on wireless.
    link_speed = 0;
    if (!s.ifname.empty())
      if (const auto v = read_text("/sys/class/net/" + s.ifname + "/speed").and_then([](const std::string& t) {
            return modules::to_int(t);
          });
          v && *v > 0 && *v < 1'000'000)
        link_speed = static_cast<std::uint32_t>(*v);
  }
};

}  // namespace nbar::net
