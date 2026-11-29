#pragma once

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "fd.hpp"

// niri's IPC socket ($NIRI_SOCKET): one JSON request per line, one JSON reply per line. The
// request "EventStream" turns a connection into a stream of events, one per line.
namespace nbar::niri {

[[nodiscard]] inline Fd connect() {
  const char* path = std::getenv("NIRI_SOCKET");
  if (!path || !*path) return Fd{};
  sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  const std::size_t n = std::strlen(path);
  if (n >= sizeof addr.sun_path) return Fd{};
  std::memcpy(addr.sun_path, path, n);
  // Non-blocking: a niri that stops reading must not stall the bar (a send then fails instead).
  Fd fd{::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0)};
  if (!fd || ::connect(fd.get(), reinterpret_cast<const sockaddr*>(&addr), sizeof addr) != 0) return Fd{};
  return fd;
}

[[nodiscard]] inline bool send_line(int fd, std::string_view line) {
  std::string out{line};
  out.push_back('\n');
  std::span<const char> rest{out};
  while (!rest.empty()) {
    const auto n = ::send(fd, rest.data(), rest.size(), MSG_NOSIGNAL);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return false;
    rest = rest.subspan(static_cast<std::size_t>(n));
  }
  return true;
}

// Requests the bar sends. Workspace ids come from niri, so they need no escaping.
[[nodiscard]] inline std::string focus_workspace(std::uint64_t id) {
  return R"({"Action":{"FocusWorkspace":{"reference":{"Id":)" + std::to_string(id) + "}}}}";
}

// Sends an action on a fresh connection and leaves it to close: niri replies with one line we
// do not need, and a connection per click keeps a slow reply from ever blocking the bar.
inline bool act(std::string_view request) {
  const Fd fd = connect();
  if (!fd) return false;
  ::shutdown(fd.get(), SHUT_RD);
  return send_line(fd.get(), request);
}

}  // namespace nbar::niri
