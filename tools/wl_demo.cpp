// Shows a bar on every output with one line of text, to check the Wayland client:
//   niri-bar-wl FONT.ttf 'TEXT'
// The colours are those of the #niri-bar rule in tests/data/style.css.

#include <fcntl.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <print>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "fd.hpp"
#include "file.hpp"
#include "mapping.hpp"
#include "paint.hpp"
#include "text/font.hpp"
#include "text/raster.hpp"
#include "text/utf8.hpp"
#include "wl/client.hpp"

namespace {

using nbar::Fd;

Fd connect_wayland() {
  const char* runtime = std::getenv("XDG_RUNTIME_DIR");
  const char* display = std::getenv("WAYLAND_DISPLAY");
  if (!display) display = "wayland-0";
  std::string path = display[0] == '/' ? display : std::string{runtime ? runtime : ""} + "/" + display;
  sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  if ((display[0] != '/' && !runtime) || path.size() >= sizeof addr.sun_path) return Fd{};
  std::memcpy(addr.sun_path, path.data(), path.size());
  Fd fd{::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0)};
  if (!fd || ::connect(fd.get(), reinterpret_cast<const sockaddr*>(&addr), sizeof addr) != 0) return Fd{};
  return fd;
}

// All fds ride on the first sendmsg; the compositor queues them until a message takes one.
bool flush(int sock, const nbar::wl::Outbox& out) {
  std::span<const std::uint8_t> bytes{out.bytes};
  std::span<const int> fds{out.fds};
  while (!bytes.empty()) {
    iovec iov{const_cast<std::uint8_t*>(bytes.data()), bytes.size()};
    msghdr msg{};
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    alignas(cmsghdr) std::array<char, CMSG_SPACE(sizeof(int) * 28)> control{};
    if (!fds.empty()) {
      if (fds.size() > 28) return false;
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

struct Pool {
  std::uint32_t output;
  Fd fd;
  nbar::Mapping map;
};

std::optional<Pool> make_pool(std::uint32_t output, std::size_t size) {
  Fd fd{::memfd_create("niri-bar", MFD_CLOEXEC | MFD_ALLOW_SEALING)};
  if (!fd || ::ftruncate(fd.get(), static_cast<off_t>(size)) != 0) return std::nullopt;
  ::fcntl(fd.get(), F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_SEAL);  // the compositor may rely on the size
  nbar::Mapping map{fd.get(), size};
  if (!map) return std::nullopt;
  return Pool{output, std::move(fd), std::move(map)};
}

void draw(std::span<std::uint8_t> frame, const nbar::wl::Target& t, const nbar::text::Font& font,
          const std::vector<char32_t>& text) {
  using nbar::paint::Rgba;
  std::span<std::uint32_t> px{reinterpret_cast<std::uint32_t*>(frame.data()),
                              static_cast<std::size_t>(t.width) * static_cast<std::size_t>(t.height)};
  nbar::paint::Canvas c{px, t.width, t.height};
  c.vertical_gradient(0, 0, t.width, t.height, {80, 80, 80, 128}, {0, 0, 0, 5});
  const std::int32_t border = std::max<std::int32_t>(1, static_cast<std::int32_t>(t.scale120 / 120));
  const Rgba edge{0x66, 0x66, 0x66, 255};
  c.blend(0, 0, t.width, border, edge);
  c.blend(0, t.height - border, t.width, border, edge);
  c.blend(0, 0, border, t.height, edge);
  c.blend(t.width - border, 0, border, t.height, edge);

  const std::int32_t px_size = static_cast<std::int32_t>((16 * std::int64_t{t.scale120} + 60) / 120);
  const std::int64_t upem = font.units_per_em();
  const auto scaled = [&](std::int64_t units) { return static_cast<std::int32_t>((units * px_size + upem / 2) / upem); };
  const std::int32_t ascent = scaled(font.ascender()), descent = -scaled(font.descender());
  const std::int32_t baseline = (t.height + ascent - descent) / 2;
  std::int64_t pen = 0;
  const std::int32_t x0 = 8 * static_cast<std::int32_t>(t.scale120) / 120;
  for (const char32_t ch : text) {
    const auto g = font.glyph(ch);
    if (const auto o = font.outline(g))
      c.glyph(nbar::text::rasterize(*o, px_size, font.units_per_em()), x0 + scaled(pen), baseline,
              {0xCC, 0xCC, 0xCC, 255});
    pen += font.advance(g);
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) {
    std::println(stderr, "usage: {} FONT TEXT", argc > 0 ? argv[0] : "niri-bar-wl");
    return 2;
  }
  const auto data = nbar::read_file(argv[1]);
  const auto font = data ? nbar::text::Font::parse(*data) : std::nullopt;
  if (!font) {
    std::println(stderr, "{} is not a readable TrueType font", argv[1]);
    return 1;
  }
  const auto text = nbar::text::decode_utf8(argv[2]);

  const Fd sock = connect_wayland();
  if (!sock) {
    std::println(stderr, "cannot connect to the Wayland display: {}", std::strerror(errno));
    return 1;
  }
  nbar::wl::Client wl{nbar::wl::Options{}};
  wl.start();
  std::vector<Pool> pools;
  std::array<std::uint8_t, 4096> buf{};
  for (;;) {
    for (const auto& t : wl.targets()) {
      if (t.new_pool) {
        std::erase_if(pools, [&](const Pool& p) { return p.output == t.output; });
        auto p = make_pool(t.output, t.pool_size);
        if (!p) {
          std::println(stderr, "cannot allocate {} bytes of shared memory", t.pool_size);
          return 1;
        }
        pools.push_back(std::move(*p));
      }
      const auto it = std::ranges::find(pools, t.output, &Pool::output);
      draw(it->map.bytes().subspan(t.offset, t.pool_size / 2), t, *font, text);
      wl.present(t, it->fd.get());
    }
    if (!flush(sock.get(), wl.take())) {
      std::println(stderr, "lost the Wayland connection");
      return 1;
    }
    std::erase_if(pools, [&](const Pool& p) { return !wl.alive(p.output); });

    pollfd p{sock.get(), POLLIN, 0};
    if (::poll(&p, 1, -1) < 0) {
      if (errno == EINTR) continue;
      return 1;
    }
    const auto n = ::recv(sock.get(), buf.data(), buf.size(), 0);
    if (n <= 0) {
      std::println(stderr, "the compositor closed the connection");
      return 1;
    }
    wl.receive(std::span{buf}.first(static_cast<std::size_t>(n)));
    if (wl.phase() == nbar::wl::Phase::failed) {
      std::println(stderr, "{}", wl.error());
      return 1;
    }
  }
}
