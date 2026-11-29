// Connects to pipewire-pulse and prints the default output and input whenever they change.
// Type + / - and Enter to step the volume by 5 %, m to toggle mute, q to quit.
//   niri-bar-pulse

#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <print>
#include <span>
#include <string>
#include <vector>

#include "fd.hpp"
#include "file.hpp"
#include "pulse/client.hpp"

namespace {

using nbar::Fd;

Fd connect_pulse(std::string& path) {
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
  Fd fd{::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0)};
  if (!fd || ::connect(fd.get(), reinterpret_cast<const sockaddr*>(&addr), sizeof addr) != 0) return Fd{};
  return fd;
}

// libpulse's lookup order; pipewire-pulse accepts any 256 bytes, so zeros stand in for a missing file.
std::vector<std::uint8_t> cookie() {
  std::vector<std::string> paths;
  if (const char* c = std::getenv("PULSE_COOKIE")) paths.emplace_back(c);
  if (const char* xdg = std::getenv("XDG_CONFIG_HOME")) paths.push_back(std::string{xdg} + "/pulse/cookie");
  if (const char* home = std::getenv("HOME")) {
    paths.push_back(std::string{home} + "/.config/pulse/cookie");
    paths.push_back(std::string{home} + "/.pulse-cookie");
  }
  for (const auto& p : paths)
    if (auto data = nbar::read_file(p.c_str()); data && data->size() == nbar::pulse::cookie_size) return *data;
  return std::vector<std::uint8_t>(nbar::pulse::cookie_size, 0);
}

bool send_all(int fd, std::span<const std::uint8_t> out) {
  while (!out.empty()) {
    const auto n = ::send(fd, out.data(), out.size(), MSG_NOSIGNAL);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return false;
    out = out.subspan(static_cast<std::size_t>(n));
  }
  return true;
}

void print(const nbar::pulse::Client& c) {
  using namespace nbar::pulse;
  if (const auto& s = c.sink())
    std::println("sink   #{} {}% {} port={} kind={} bluetooth={} name={}", s->index, percent(s->volume),
                 s->muted ? "muted" : "on", s->port, port_kind(*s).empty() ? "default" : port_kind(*s),
                 is_bluetooth(*s), s->name);
  else
    std::println("sink   none");
  if (const auto& s = c.source())
    std::println("source #{} {}% {} port={} name={}", s->index, percent(s->volume), s->muted ? "muted" : "on",
                 s->port, s->name);
  else
    std::println("source none");
  std::fflush(stdout);
}

}  // namespace

int main() {
  std::string path;
  const Fd sock = connect_pulse(path);
  if (!sock) {
    std::println(stderr, "cannot connect to {}: {}", path.empty() ? "(no XDG_RUNTIME_DIR)" : path,
                 std::strerror(errno));
    return 1;
  }
  nbar::pulse::Client client;
  if (!send_all(sock.get(), client.start(cookie()))) return 1;

  std::uint64_t shown = 0;
  std::array<std::uint8_t, 4096> buf{};
  std::array<pollfd, 2> fds{{{sock.get(), POLLIN, 0}, {STDIN_FILENO, POLLIN, 0}}};
  for (;;) {
    if (::poll(fds.data(), fds.size(), -1) < 0) {
      if (errno == EINTR) continue;
      return 1;
    }
    if (fds[0].revents & (POLLIN | POLLHUP | POLLERR)) {
      const auto n = ::recv(sock.get(), buf.data(), buf.size(), 0);
      if (n <= 0) {
        std::println(stderr, "server closed the connection");
        return 1;
      }
      if (!send_all(sock.get(), client.receive(std::span{buf}.first(static_cast<std::size_t>(n))))) return 1;
      if (client.phase() == nbar::pulse::Phase::failed) {
        std::println(stderr, "protocol error: {}", client.error());
        return 1;
      }
      if (client.revision() != shown) {
        shown = client.revision();
        print(client);
      }
    }
    if (fds[1].revents & (POLLIN | POLLHUP)) {
      const auto n = ::read(STDIN_FILENO, buf.data(), buf.size());
      if (n <= 0) fds[1].fd = -1;  // stdin closed: keep listening
      for (const auto c : std::span{buf}.first(n > 0 ? static_cast<std::size_t>(n) : 0)) {
        std::vector<std::uint8_t> out;
        if (c == '+') out = client.scroll(5, 200);
        else if (c == '-') out = client.scroll(-5, 200);
        else if (c == 'm') out = client.toggle_mute();
        else if (c == 'q') return 0;
        if (!send_all(sock.get(), out)) return 1;
      }
    }
  }
}
