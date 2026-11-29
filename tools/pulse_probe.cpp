// Connects to pipewire-pulse and prints the default output and input whenever they change.
// Type + / - and Enter to step the volume by 5 %, m to toggle mute, q to quit.
//   niri-bar-pulse

#include <poll.h>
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

#include "pulse/client.hpp"
#include "pulse/io.hpp"

namespace {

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
  const nbar::Fd sock = nbar::pulse::connect_server(path);
  if (!sock) {
    std::println(stderr, "cannot connect to {}: {}", path.empty() ? "(no XDG_RUNTIME_DIR)" : path,
                 std::strerror(errno));
    return 1;
  }
  nbar::pulse::Client client;
  if (!nbar::pulse::send_all(sock.get(), client.start(nbar::pulse::cookie()))) return 1;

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
      if (!nbar::pulse::send_all(sock.get(), client.receive(std::span{buf}.first(static_cast<std::size_t>(n))))) return 1;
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
        if (!nbar::pulse::send_all(sock.get(), out)) return 1;
      }
    }
  }
}
