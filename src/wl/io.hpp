#pragma once

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <utility>

#include "fd.hpp"
#include "mapping.hpp"
#include "wl/wire.hpp"

// The I/O half of the Wayland client: the socket, sending with fds, shared memory.
namespace nbar::wl {

// $WAYLAND_DISPLAY (default wayland-0), relative to $XDG_RUNTIME_DIR unless absolute.
[[nodiscard]] inline Fd connect_display() {
  const char* runtime = std::getenv("XDG_RUNTIME_DIR");
  const char* display = std::getenv("WAYLAND_DISPLAY");
  if (!display) display = "wayland-0";
  const bool absolute = display[0] == '/';
  if (!absolute && !runtime) return Fd{};
  const std::string path = absolute ? display : std::string{runtime} + "/" + display;
  sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  if (path.size() >= sizeof addr.sun_path) return Fd{};
  std::memcpy(addr.sun_path, path.data(), path.size());
  Fd fd{::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0)};
  if (!fd || ::connect(fd.get(), reinterpret_cast<const sockaddr*>(&addr), sizeof addr) != 0) return Fd{};
  return fd;
}

// Sends everything queued. All fds ride on the first sendmsg; the compositor queues them
// until a message takes one.
[[nodiscard]] inline bool flush(int sock, const Outbox& out) {
  constexpr std::size_t max_fds = 28;  // libwayland's limit per message
  std::span<const std::uint8_t> bytes{out.bytes};
  std::span<const int> fds{out.fds};
  if (fds.size() > max_fds) return false;
  while (!bytes.empty()) {
    iovec iov{const_cast<std::uint8_t*>(bytes.data()), bytes.size()};  // sendmsg does not write through it
    msghdr msg{};
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    alignas(cmsghdr) std::array<char, CMSG_SPACE(sizeof(int) * max_fds)> control{};
    if (!fds.empty()) {
      msg.msg_control = control.data();
      msg.msg_controllen = CMSG_SPACE(sizeof(int) * fds.size());
      cmsghdr* c = CMSG_FIRSTHDR(&msg);
      c->cmsg_level = SOL_SOCKET;
      c->cmsg_type = SCM_RIGHTS;
      c->cmsg_len = CMSG_LEN(sizeof(int) * fds.size());
      std::memcpy(CMSG_DATA(c), fds.data(), sizeof(int) * fds.size());
    }
    const auto n = ::sendmsg(sock, &msg, MSG_NOSIGNAL);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return false;
    bytes = bytes.subspan(static_cast<std::size_t>(n));
    fds = {};
  }
  return true;
}

// A bar's shared memory: a sealed memfd and its mapping.
struct Pool {
  std::uint32_t output;
  Fd fd;
  Mapping map;
  bool tooltip = false;  // the output's tooltip popup rather than its bar
};

[[nodiscard]] inline std::optional<Pool> make_pool(std::uint32_t output, std::size_t size) {
  Fd fd{::memfd_create("niri-bar", MFD_CLOEXEC | MFD_ALLOW_SEALING)};
  if (!fd || ::ftruncate(fd.get(), static_cast<off_t>(size)) != 0) return std::nullopt;
  ::fcntl(fd.get(), F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_SEAL);  // the compositor may rely on the size
  Mapping map{fd.get(), size};
  if (!map) return std::nullopt;
  return Pool{output, std::move(fd), std::move(map)};
}

}  // namespace nbar::wl
