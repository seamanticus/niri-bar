// Compile-time checks of the Wayland message table against protocols/*.xml (via
// tests/wl_protocol_fixture.hpp, from tools/wl_protocol_fixture.py) and of the client
// against hand-built compositor events.

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <initializer_list>
#include <meta>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "wl/client.hpp"
#include "wl/protocol.hpp"
#include "wl/wire.hpp"
#include "wl_protocol_fixture.hpp"

namespace {

using namespace nbar;

// GCC 16 reports each template-for expansion as shadowing the previous one.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wshadow"
// proof: exhaustive (reflection visits every constant in wl::msg; each must equal its XML row)
consteval bool table_matches_xml() {
  std::size_t checked = 0;
  template for (constexpr auto m : std::define_static_array(
                    std::meta::members_of(^^wl::msg, std::meta::access_context::unchecked()))) {
    if constexpr (std::meta::is_variable(m)) {
      const wl::Message& mine = [:m:];
      const bool event = mine.dir == wl::Dir::event;
      const auto row = std::ranges::find_if(fixture::wl_messages, [&](const auto& r) {
        return r.interface == mine.interface && r.name == mine.name && r.event == event;
      });
      if (row == fixture::wl_messages.end() || row->opcode != mine.opcode || row->signature != mine.signature ||
          row->since != mine.since)
        return false;
      ++checked;
    }
  }
  return checked == 69;  // a new constant must be counted here too
}
#pragma GCC diagnostic pop
static_assert(table_matches_xml());

using Bytes = std::vector<std::uint8_t>;

// Compositor-side encoder, written apart from wl::Request.
struct Ev {
  Bytes args;
  constexpr Ev& u(std::uint32_t v) {
    for (int s = 0; s < 32; s += 8) args.push_back(static_cast<std::uint8_t>(v >> s));
    return *this;
  }
  constexpr Ev& i(std::int32_t v) { return u(std::bit_cast<std::uint32_t>(v)); }
  constexpr Ev& s(std::string_view str) {
    u(static_cast<std::uint32_t>(str.size() + 1));
    args.insert(args.end(), str.begin(), str.end());
    args.push_back(0);
    while (args.size() % 4) args.push_back(0);
    return *this;
  }
  [[nodiscard]] constexpr Bytes on(std::uint32_t object, std::uint16_t opcode) const {
    Ev h;
    h.u(object).u(static_cast<std::uint32_t>((8 + args.size()) << 16 | opcode));
    h.args.insert(h.args.end(), args.begin(), args.end());
    return h.args;
  }
};

constexpr Bytes cat(std::initializer_list<Bytes> parts) {
  Bytes out;
  for (const auto& p : parts) out.insert(out.end(), p.begin(), p.end());
  return out;
}

struct Sent {
  std::uint32_t object;
  std::uint16_t opcode;
  friend constexpr bool operator==(Sent, Sent) = default;
};

constexpr std::vector<Sent> requests(const wl::Outbox& o) {
  std::vector<Sent> out;
  std::size_t at = 0;
  while (at + 8 <= o.bytes.size()) {
    const auto word = wl::le32(o.bytes, at + 4).value_or(0);
    out.push_back({wl::le32(o.bytes, at).value_or(0), static_cast<std::uint16_t>(word & 0xFFFF)});
    at += word >> 16;
  }
  return out;
}

// evidence: witnesses (string padding, nullable object, fd out of band)
constexpr bool encodes_exactly() {
  wl::Outbox o;
  wl::Request{2, wl::msg::registry_bind}.u32(7).string("wl_shm").u32(1).new_id(5).into(o);
  wl::Request{10, wl::msg::surface_attach}.object(0).i32(-1).i32(0).into(o);
  wl::Request{5, wl::msg::shm_create_pool}.new_id(20).fd(9).i32(4096).into(o);
  // bind: header 8, name 4, string 4 + 8 ("wl_shm\0" padded), version 4, id 4
  return o.fds == std::vector<int>{9} && o.bytes.size() == 32 + 20 + 16 &&
         std::ranges::equal(std::span{o.bytes}.first(32), Ev{}.u(7).s("wl_shm").u(1).u(5).on(2, 0)) &&
         std::ranges::equal(std::span{o.bytes}.subspan(32, 20), Ev{}.u(0).u(0xFFFFFFFF).u(0).on(10, 1)) &&
         std::ranges::equal(std::span{o.bytes}.subspan(52), Ev{}.u(20).u(4096).on(5, 0));
}
static_assert(encodes_exactly());

// Ids in allocation order: 2 registry, 3 sync; binds 4 compositor, 5 shm, 6 layer shell,
// 7 output, 8 viewporter, 9 fractional; bar 10 surface, 11 fractional scale, 12 viewport,
// 13 layer surface; pool 14, buffers 15 and 16.
constexpr Bytes initial_globals() {
  Bytes b;
  for (const auto& e : {Ev{}.u(1).s("wl_compositor").u(6).on(2, 0), Ev{}.u(2).s("wl_shm").u(2).on(2, 0),
                        Ev{}.u(3).s("zwlr_layer_shell_v1").u(5).on(2, 0), Ev{}.u(4).s("wl_output").u(4).on(2, 0),
                        Ev{}.u(5).s("wp_viewporter").u(1).on(2, 0),
                        Ev{}.u(6).s("wp_fractional_scale_manager_v1").u(1).on(2, 0), Ev{}.u(0).on(3, 0)})
    b.insert(b.end(), e.begin(), e.end());
  return b;
}

constexpr wl::Client running() {
  wl::Client c{wl::Options{}};
  c.start();
  c.receive(initial_globals());
  (void)c.take();
  return c;
}

// evidence: witnesses (handshake, bar creation order and arguments)
constexpr bool creates_bar() {
  wl::Client c{wl::Options{}};
  c.start();
  if (requests(c.take()) != std::vector<Sent>{{1, 1}, {1, 0}}) return false;
  c.receive(initial_globals());
  const auto out = c.take();
  const std::vector<Sent> want{{2, 0}, {2, 0}, {2, 0}, {2, 0}, {2, 0},  {2, 0},  {4, 0},  {9, 1},
                               {8, 1}, {6, 0}, {13, 0}, {13, 1}, {13, 2}, {10, 6}};
  // get_layer_surface: new id 13, surface 10, output 7, layer top, namespace
  const Bytes layer = Ev{}.u(13).u(10).u(7).u(2).s("niri-bar").on(6, 0);
  const Bytes zone = Ev{}.u(24).on(13, 2);
  const auto has = [&](const Bytes& m) {
    return std::ranges::search(out.bytes, m).begin() != out.bytes.end();
  };
  return c.phase() == wl::Phase::running && requests(out) == want && has(layer) && has(zone) &&
         has(Ev{}.u(1 | 4 | 8).on(13, 1)) && c.targets().empty();
}
static_assert(creates_bar());

// evidence: witnesses (configure is acked; scale 1.5 through the viewport; double buffering)
constexpr bool draws_frames() {
  auto c = running();
  c.receive(Ev{}.u(77).u(2560).u(24).on(13, 0));
  c.receive(Ev{}.u(180).on(11, 0));
  if (requests(c.take()) != std::vector<Sent>{{13, 6}}) return false;
  const auto t = c.targets();
  if (t.size() != 1 || t[0].width != 3840 || t[0].height != 36 || t[0].stride != 3840 * 4 || !t[0].new_pool ||
      t[0].pool_size != 2 * 3840 * 4 * 36 || t[0].slot != 0 || t[0].output != 4)
    return false;
  c.present(t[0], 42);
  const auto first = c.take();
  if (first.fds != std::vector<int>{42} ||
      requests(first) != std::vector<Sent>{{5, 0}, {14, 0}, {14, 0}, {14, 1}, {10, 1}, {10, 9}, {12, 2}, {10, 6}})
    return false;
  if (!c.targets().empty()) return false;  // nothing changed since
  c.invalidate();
  const auto second = c.targets();
  if (second.size() != 1 || second[0].new_pool || second[0].slot != 1 || second[0].offset != 3840 * 4 * 36)
    return false;
  c.present(second[0], -1);
  if (!c.take().fds.empty()) return false;
  c.invalidate();
  if (!c.targets().empty()) return false;  // both buffers on screen
  c.receive(Ev{}.on(15, 0));                // compositor releases the first
  const auto third = c.targets();
  return third.size() == 1 && third[0].slot == 0 && !third[0].new_pool;
}
static_assert(draws_frames());

// evidence: witnesses (1366 x 1.25 = 1707.5 rounds half away from zero, as the protocol rounds sizes)
constexpr bool rounds_half_up() {
  auto c = running();
  c.receive(Ev{}.u(1).u(1366).u(24).on(13, 0));
  c.receive(Ev{}.u(150).on(11, 0));
  const auto t = c.targets();
  return t.size() == 1 && t[0].width == 1708 && t[0].height == 30;
}
static_assert(rounds_half_up());

// evidence: witnesses (integer scale without fractional-scale; resize makes a new pool)
constexpr bool integer_scale() {
  wl::Client c{wl::Options{.height = 30, .exclusive = false, .bottom = true}};
  c.start();
  Bytes g;
  for (const auto& e : {Ev{}.u(1).s("wl_compositor").u(6).on(2, 0), Ev{}.u(2).s("wl_shm").u(1).on(2, 0),
                        Ev{}.u(3).s("zwlr_layer_shell_v1").u(1).on(2, 0), Ev{}.u(4).s("wl_output").u(4).on(2, 0),
                        Ev{}.u(0).on(3, 0)})
    g.insert(g.end(), e.begin(), e.end());
  c.receive(g);
  // ids: 4 compositor, 5 shm, 6 layer shell, 7 output, 8 surface, 9 layer surface
  const auto made = c.take();
  if (std::ranges::search(made.bytes, Ev{}.u(0).on(9, 2)).begin() == made.bytes.end()) return false;
  if (std::ranges::search(made.bytes, Ev{}.u(2 | 4 | 8).on(9, 1)).begin() == made.bytes.end()) return false;
  c.receive(Ev{}.u(1).u(1920).u(30).on(9, 0));
  c.receive(Ev{}.u(2).on(8, 2));
  auto t = c.targets();
  if (t.size() != 1 || t[0].width != 3840 || t[0].height != 60) return false;
  (void)c.take();
  c.present(t[0], 3);
  const auto out = c.take();
  if (std::ranges::search(out.bytes, Ev{}.u(2).on(8, 8)).begin() == out.bytes.end()) return false;
  c.receive(Ev{}.u(2).u(1280).u(30).on(9, 0));
  t = c.targets();
  return t.size() == 1 && t[0].new_pool && t[0].width == 2560;
}
static_assert(integer_scale());

// evidence: witnesses (unplugging an output destroys its bar; a new one gets a bar at once)
constexpr bool hotplug() {
  auto c = running();
  c.receive(Ev{}.u(4).on(2, 1));
  const auto gone = c.take();
  const std::vector<Sent> want{{11, 0}, {13, 7}, {12, 0}, {10, 0}, {7, 0}};
  auto got = requests(gone);
  std::ranges::sort(got, {}, [](Sent s) { return std::pair{s.object, s.opcode}; });
  auto sorted = want;
  std::ranges::sort(sorted, {}, [](Sent s) { return std::pair{s.object, s.opcode}; });
  if (got != sorted || c.alive(4)) return false;
  c.receive(Ev{}.u(9).s("wl_output").u(4).on(2, 0));
  return c.alive(9) && requests(c.take()).size() == 1 + 8;  // bind, then the eight bar requests
}
static_assert(hotplug());

// evidence: witnesses (rejected: missing layer shell, old compositor, protocol error, malformed size)
constexpr bool fails_with(std::span<const Bytes> events) {
  wl::Client c{wl::Options{}};
  c.start();
  for (const auto& e : events) c.receive(e);
  return c.phase() == wl::Phase::failed && !c.error().empty();
}
constexpr bool rejections() {
  const Bytes compositor = Ev{}.u(1).s("wl_compositor").u(6).on(2, 0), shm = Ev{}.u(2).s("wl_shm").u(1).on(2, 0),
              done = Ev{}.u(0).on(3, 0);
  const std::array no_layer{compositor, shm, done};
  const std::array old_compositor{Ev{}.u(1).s("wl_compositor").u(3).on(2, 0), shm,
                                  Ev{}.u(3).s("zwlr_layer_shell_v1").u(1).on(2, 0), done};
  const std::array error{Ev{}.u(1).u(0).s("bad things").on(1, 0)};
  const std::array odd_size{Bytes{2, 0, 0, 0, 0, 0, 10, 0, 0, 0}};
  return fails_with(no_layer) && fails_with(old_compositor) && fails_with(error) && fails_with(odd_size);
}
static_assert(rejections());

// evidence: witnesses (one byte at a time equals one read)
constexpr bool split_reads() {
  wl::Client a{wl::Options{}}, b{wl::Options{}};
  a.start(), b.start();
  const auto all = initial_globals();
  a.receive(all);
  for (const auto byte : all) b.receive(std::span{&byte, 1});
  return a.take().bytes == b.take().bytes && b.phase() == wl::Phase::running;
}
static_assert(split_reads());

// A session with a seat and cursor shapes. ids: 2 registry, 3 sync, 4 compositor, 5 shm,
// 6 layer shell, 7 output, 8 seat, 9 cursor-shape manager; bar 10 surface, 11 layer surface;
// after capabilities 12 pointer, 13 cursor-shape device.
constexpr wl::Client with_pointer() {
  wl::Client c{wl::Options{}};
  c.start();
  Bytes g;
  for (const auto& e : {Ev{}.u(1).s("wl_compositor").u(6).on(2, 0), Ev{}.u(2).s("wl_shm").u(1).on(2, 0),
                        Ev{}.u(3).s("zwlr_layer_shell_v1").u(1).on(2, 0), Ev{}.u(4).s("wl_output").u(4).on(2, 0),
                        Ev{}.u(5).s("wl_seat").u(9).on(2, 0), Ev{}.u(6).s("wp_cursor_shape_manager_v1").u(1).on(2, 0),
                        Ev{}.u(0).on(3, 0), Ev{}.u(1 | 2).on(8, 0)})
    g.insert(g.end(), e.begin(), e.end());
  c.receive(g);
  return c;
}

constexpr std::uint32_t fx(std::int32_t px) { return static_cast<std::uint32_t>(px * 256); }

// evidence: witnesses (seat bound at v5; pointer and cursor device created; cursor set on enter)
constexpr bool pointer_setup() {
  auto c = with_pointer();
  const auto out = c.take();
  const auto has = [&](const Bytes& m) { return std::ranges::search(out.bytes, m).begin() != out.bytes.end(); };
  if (!has(Ev{}.u(5).s("wl_seat").u(5).u(8).on(2, 0)) || !has(Ev{}.u(12).on(8, 0)) || !has(Ev{}.u(13).u(12).on(9, 1)))
    return false;
  c.receive(Ev{}.u(40).u(10).u(fx(100)).u(fx(5)).on(12, 0));
  const auto entered = c.take();
  return requests(entered) == std::vector<Sent>{{13, 1}} &&
         std::ranges::equal(entered.bytes, Ev{}.u(40).u(1).on(13, 1)) && c.hover() == wl::Hover{4, 100};
}
static_assert(pointer_setup());

constexpr std::vector<wl::PointerEvent> after(std::vector<Bytes> events) {
  auto c = with_pointer();
  (void)c.take();
  c.receive(Ev{}.u(40).u(10).u(fx(100)).u(fx(5)).on(12, 0));
  for (const auto& e : events) c.receive(e);
  return c.take_input();
}
using wl::Input;

// evidence: witnesses (press reported, release not; unknown buttons ignored; position follows motion)
static_assert(after({Ev{}.u(1).u(0).u(0x110).u(1).on(12, 3), Ev{}.u(1).u(0).u(0x110).u(0).on(12, 3),
                     Ev{}.u(0).u(fx(250)).u(fx(3)).on(12, 2), Ev{}.u(2).u(0).u(0x111).u(1).on(12, 3),
                     Ev{}.u(3).u(0).u(0x115).u(1).on(12, 3)}) ==
              std::vector<wl::PointerEvent>{{4, 100, Input::left}, {4, 250, Input::right}});
// evidence: witnesses (Linux button codes: left 0x110, right 0x111, middle 0x112, back 0x113, forward 0x114)
static_assert(after({Ev{}.u(1).u(0).u(0x112).u(1).on(12, 3), Ev{}.u(1).u(0).u(0x113).u(1).on(12, 3),
                     Ev{}.u(1).u(0).u(0x114).u(1).on(12, 3)}) ==
              std::vector<wl::PointerEvent>{{4, 100, Input::middle}, {4, 100, Input::back}, {4, 100, Input::forward}});
// evidence: witnesses (wheel notches win over the smooth value of their frame; both axes)
static_assert(after({Ev{}.u(0).u(0).u(fx(15)).on(12, 4), Ev{}.u(0).i(2).on(12, 8), Ev{}.on(12, 5),
                     Ev{}.u(1).i(-1).on(12, 8), Ev{}.on(12, 5)}) ==
              std::vector<wl::PointerEvent>{{4, 100, Input::scroll_down}, {4, 100, Input::scroll_down},
                                            {4, 100, Input::scroll_left}});
// evidence: witnesses (touchpad: smooth scroll accumulates to one step per 10 units, remainder kept)
static_assert(after({Ev{}.u(0).u(0).u(fx(-6)).on(12, 4), Ev{}.on(12, 5), Ev{}.u(0).u(0).u(fx(-6)).on(12, 4),
                     Ev{}.on(12, 5), Ev{}.u(0).u(0).u(fx(-9)).on(12, 4), Ev{}.on(12, 5)}) ==
              std::vector<wl::PointerEvent>{{4, 100, Input::scroll_up}, {4, 100, Input::scroll_up}});
// evidence: witnesses (nothing after leave; nothing on another program's surface)
static_assert(after({Ev{}.u(1).u(10).on(12, 1), Ev{}.u(1).u(0).u(0x110).u(1).on(12, 3)}).empty());
constexpr bool foreign_surface() {
  auto c = with_pointer();
  c.receive(Ev{}.u(40).u(99).u(fx(1)).u(fx(1)).on(12, 0));
  c.receive(Ev{}.u(1).u(0).u(0x110).u(1).on(12, 3));
  return c.take_input().empty() && !c.hover();
}
static_assert(foreign_surface());

// A bar with xdg_wm_base. ids: 2 registry, 3 sync, 4 compositor, 5 shm, 6 layer shell, 7 output,
// 8 wm_base; bar 9 surface, 10 layer surface (configured 800 x 24); tooltip 11 surface,
// 12 xdg_surface, 13 positioner, 14 popup.
constexpr wl::Client with_popups() {
  wl::Client c{wl::Options{}};
  c.start();
  Bytes g;
  for (const auto& e : {Ev{}.u(1).s("wl_compositor").u(6).on(2, 0), Ev{}.u(2).s("wl_shm").u(1).on(2, 0),
                        Ev{}.u(3).s("zwlr_layer_shell_v1").u(1).on(2, 0), Ev{}.u(4).s("wl_output").u(4).on(2, 0),
                        Ev{}.u(5).s("xdg_wm_base").u(6).on(2, 0), Ev{}.u(0).on(3, 0), Ev{}.u(1).u(800).u(24).on(10, 0)})
    g.insert(g.end(), e.begin(), e.end());
  c.receive(g);
  (void)c.take();
  return c;
}

// evidence: witnesses (a tooltip: surface, xdg_surface, positioner below the anchor, popup on the layer
// surface, the positioner destroyed, a bare commit; nothing drawn until configured)
constexpr bool tooltip_created() {
  auto c = with_popups();
  c.show_tooltip(4, 100, 40, 200, 150);
  const auto out = c.take();
  const std::vector<Sent> want{{4, 0},  {8, 2},  {8, 1},  {13, 1}, {13, 2}, {13, 3}, {13, 4},
                               {13, 5}, {12, 2}, {10, 5}, {13, 0}, {11, 6}};
  const auto has = [&](const Bytes& m) { return std::ranges::search(out.bytes, m).begin() != out.bytes.end(); };
  if (requests(out) != want || !has(Ev{}.u(200).u(150).on(13, 1)) || !has(Ev{}.u(100).u(0).u(40).u(24).on(13, 2)) ||
      !has(Ev{}.u(2).on(13, 3)) || !has(Ev{}.u(1 | 8).on(13, 5)) || !has(Ev{}.u(14).u(0).u(13).on(12, 2)) ||
      !has(Ev{}.u(14).on(10, 5)) || !c.tooltip_shown(4))
    return false;
  for (const auto& t : c.targets())
    if (t.tooltip) return false;
  c.receive(cat({Ev{}.u(0).u(0).i(210).i(150).on(14, 0), Ev{}.u(7).on(12, 0)}));
  const auto acked = c.take();
  const auto targets = c.targets();
  return requests(acked) == std::vector<Sent>{{12, 4}} && std::ranges::any_of(targets, [](const wl::Target& t) {
    return t.tooltip && t.width == 210 && t.height == 150 && t.new_pool;
  });
}
static_assert(tooltip_created());

// evidence: witnesses (same anchor and size: reused; a change: replaced, destroyed in xdg-shell's order)
constexpr bool tooltip_replaced() {
  auto c = with_popups();
  c.show_tooltip(4, 100, 40, 200, 150);
  (void)c.take();
  c.show_tooltip(4, 100, 40, 200, 150);
  if (!c.take().bytes.empty()) return false;
  c.show_tooltip(4, 100, 40, 200, 170);
  const auto r = requests(c.take());
  return r.size() > 3 && r[0] == Sent{14, 0} && r[1] == Sent{12, 0} && r[2] == Sent{11, 0} && c.tooltip_shown(4);
}
static_assert(tooltip_replaced());

// evidence: witnesses (popup_done and hide_tooltip close it; ping is answered with pong)
constexpr bool tooltip_closed() {
  auto c = with_popups();
  c.show_tooltip(4, 0, 10, 50, 20);
  (void)c.take();
  c.receive(Ev{}.on(14, 1));
  if (c.tooltip_shown(4) || requests(c.take()) != std::vector<Sent>{{14, 0}, {12, 0}, {11, 0}}) return false;
  c.show_tooltip(4, 0, 10, 50, 20);
  c.hide_tooltip(4);
  c.receive(Ev{}.u(99).on(8, 0));
  const auto out = c.take();
  return !c.tooltip_shown(4) && std::ranges::search(out.bytes, Ev{}.u(99).on(8, 3)).begin() != out.bytes.end();
}
static_assert(tooltip_closed());

// evidence: witnesses (no xdg_wm_base, or a bar not yet configured: no tooltip)
constexpr bool tooltip_needs_shell() {
  auto c = running();
  c.show_tooltip(4, 0, 10, 50, 20);
  auto d = with_popups();
  d.show_tooltip(99, 0, 10, 50, 20);
  return !c.tooltip_shown(4) && c.take().bytes.empty() && !d.tooltip_shown(99);
}
static_assert(tooltip_needs_shell());

// evidence: witnesses (a tooltip buffer's release frees the tooltip's slot, not the bar's)
constexpr bool tooltip_buffers() {
  auto c = with_popups();
  c.show_tooltip(4, 0, 10, 50, 20);
  c.receive(cat({Ev{}.u(0).u(0).i(50).i(20).on(14, 0), Ev{}.u(1).on(12, 0)}));
  (void)c.take();
  for (const auto& t : c.targets()) c.present(t, 3);  // bar: pool 15, buffers 16 17; tooltip: pool 18, buffers 19 20
  (void)c.take();
  c.invalidate();
  for (const auto& t : c.targets()) c.present(t, 3);  // both second slots now on screen
  c.invalidate();
  if (!c.targets().empty()) return false;
  c.receive(Ev{}.on(19, 0));  // the tooltip's first buffer comes back
  const auto t = c.targets();
  return t.size() == 1 && t[0].tooltip && t[0].slot == 0;
}
static_assert(tooltip_buffers());

}  // namespace
