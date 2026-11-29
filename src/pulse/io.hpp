#pragma once

#include <sys/socket.h>
#include <sys/un.h>

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <span>
#include <string>
#include <vector>

#include "fd.hpp"
#include "file.hpp"
#include "pulse/wire.hpp"

// The I/O half of the pulse client: the server's socket and the auth cookie.
namespace nbar::pulse {

// $PULSE_SERVER when it is a unix: path, else $XDG_RUNTIME_DIR/pulse/native. path is set to
// the one tried, for messages.
[[nodiscard]] inline Fd connect_server(std::string& path) {
  if (const char* server = std::getenv("PULSE_SERVER"); server && std::strncmp(server, "unix:", 5) == 0)
    path = server + 5;
  else if (const char* runtime = std::getenv("XDG_RUNTIME_DIR"))
    path = std::string{runtime} + "/pulse/native";
  else
    return Fd{};
  sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  if (path.size() >= sizeof addr.sun_path) return Fd{};
  std::memcpy(addr.sun_path, path.data(), path.size());
  // Non-blocking: a server that stops reading fails the send (and the bar reconnects) instead
  // of stalling every other module.
  Fd fd{::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0)};
  if (!fd || ::connect(fd.get(), reinterpret_cast<const sockaddr*>(&addr), sizeof addr) != 0) return Fd{};
  return fd;
}

// libpulse's lookup order; pipewire-pulse accepts any 256 bytes, so zeros stand in for a missing file.
[[nodiscard]] inline std::vector<std::uint8_t> cookie() {
  std::vector<std::string> paths;
  if (const char* c = std::getenv("PULSE_COOKIE")) paths.emplace_back(c);
  if (const char* xdg = std::getenv("XDG_CONFIG_HOME")) paths.push_back(std::string{xdg} + "/pulse/cookie");
  if (const char* home = std::getenv("HOME")) {
    paths.push_back(std::string{home} + "/.config/pulse/cookie");
    paths.push_back(std::string{home} + "/.pulse-cookie");
  }
  for (const auto& p : paths)
    if (auto data = read_file(p.c_str()); data && data->size() == cookie_size) return *data;
  return std::vector<std::uint8_t>(cookie_size, 0);
}

[[nodiscard]] inline bool send_all(int fd, std::span<const std::uint8_t> out) {
  while (!out.empty()) {
    const auto n = ::send(fd, out.data(), out.size(), MSG_NOSIGNAL);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return false;  // includes EAGAIN: the server is not reading, treat it as gone
    out = out.subspan(static_cast<std::size_t>(n));
  }
  return true;
}

}  // namespace nbar::pulse
