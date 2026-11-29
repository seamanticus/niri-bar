// Compile-time checks of the pixel operations.

#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>
#include <vector>

#include "paint.hpp"

namespace {

using namespace nbar::paint;

// proof: exhaustive (every byte and alpha: 255 is the identity, 0 annihilates, result never exceeds either factor)
consteval bool mul255_laws() {
  for (std::uint32_t x = 0; x < 256; ++x) {
    if (mul255(x, 255) != x || mul255(x, 0) != 0) return false;
    for (std::uint32_t a = 0; a < 256; ++a)
      if (mul255(x, a) > x || mul255(x, a) > a || mul255(x, a) != mul255(a, x)) return false;
  }
  return true;
}
static_assert(mul255_laws());

// proof: exhaustive (per channel and alpha: transparent source is the identity, opaque source replaces)
consteval bool over_laws() {
  for (std::uint32_t v = 0; v < 256; ++v) {
    const std::uint32_t d = v << 24 | v << 16 | (255 - v) << 8 | v / 2;
    if (over(0, d) != d) return false;
    if (over(0xFF000000u | v << 16, d) != (0xFF000000u | v << 16)) return false;
  }
  return true;
}
static_assert(over_laws());

// The blend formula without over()'s fast paths, as it was before them.
constexpr std::uint32_t over_reference(std::uint32_t src, std::uint32_t dst) {
  const std::uint32_t inv = 255 - (src >> 24);
  std::uint32_t out = 0;
  for (int s = 0; s < 32; s += 8) out |= std::min<std::uint32_t>(255, (src >> s & 0xFF) + mul255(dst >> s & 0xFF, inv)) << s;
  return out;
}

// proof: exhaustive (a channel's result depends only on its own src and dst bytes and src alpha, so every
// source byte against every destination byte covers both fast paths: opaque src, and src 0)
consteval bool over_matches_reference() {
  for (std::uint32_t v = 0; v < 256; ++v)
    for (std::uint32_t d = 0; d < 256; ++d) {
      const std::uint32_t dst = d << 24 | d << 16 | d << 8 | d;
      if (over(0xFF000000u | v << 16 | v << 8 | v, dst) != over_reference(0xFF000000u | v << 16 | v << 8 | v, dst)) return false;
      if (over(0, dst) != over_reference(0, dst)) return false;
    }
  return true;
}
static_assert(over_matches_reference());

// evidence: witnesses (a rounded, half-transparent box with a two-colour mask and a translucent gradient,
// clipped by the canvas: blend_masked and blend_gradient match their per-pixel definitions)
consteval bool blends_match_reference() {
  constexpr std::int32_t w = 9, h = 7;
  std::vector<std::uint32_t> a(w * h, 0xFF202020u), b(w * h, 0xFF202020u);
  Canvas c{a, w, h};
  const auto cover = [](std::int32_t px, std::int32_t py) { return rounded_coverage(px, py, -1, 0, 9, 8, 3); };
  const auto colour = [](std::int32_t row, std::int32_t col) {
    // {0,0,0,0} first: the colour blend_masked's cache starts with
    return row == 0 ? Rgba{0, 0, 0, 0} : (row + col) % 3 ? Rgba{200, 40, 10, 128} : Rgba{0, 90, 255, 255};
  };
  c.blend_masked(-1, 0, 9, 8, colour, cover);
  c.blend_gradient(1, -1, 6, 5, {80, 80, 80, 128}, {0, 0, 0, 5}, true, false);
  c.blend_gradient(0, 2, 8, 3, {255, 0, 0, 255}, {0, 0, 255, 0}, false, true);
  // The same, pixel by pixel as before the fast paths.
  const auto at = [&](std::int32_t x, std::int32_t y) -> std::uint32_t& { return b[static_cast<std::size_t>(y * w + x)]; };
  for (std::int32_t row = 0; row < 8; ++row)
    for (std::int32_t col = 0; col < 9; ++col) {
      const std::int32_t x = col - 1, y = row;
      if (x < 0 || x >= w || y >= h) continue;
      if (const auto k = cover(x, y)) at(x, y) = over_reference(scaled(premultiply(colour(row, col)), k), at(x, y));
    }
  const auto gradient = [&](std::int32_t x0, std::int32_t y0, std::int32_t gw, std::int32_t gh, Rgba from, Rgba to,
                            bool vertical, bool reverse) {
    if (reverse) std::swap(from, to);
    const std::int32_t span = std::max(1, (vertical ? gh : gw) - 1);
    const auto lerp = [&](std::uint8_t p, std::uint8_t q, std::int32_t t) {
      return static_cast<std::uint8_t>((p * (span - t) + q * t + span / 2) / span);
    };
    for (std::int32_t row = 0; row < gh; ++row)
      for (std::int32_t col = 0; col < gw; ++col) {
        const std::int32_t x = x0 + col, y = y0 + row;
        if (x < 0 || x >= w || y < 0 || y >= h) continue;
        const std::int32_t t = std::min(vertical ? row : col, span);
        at(x, y) = over_reference(premultiply({lerp(from.r, to.r, t), lerp(from.g, to.g, t), lerp(from.b, to.b, t),
                                               lerp(from.a, to.a, t)}),
                                  at(x, y));
      }
  };
  gradient(1, -1, 6, 5, {80, 80, 80, 128}, {0, 0, 0, 5}, true, false);
  gradient(0, 2, 8, 3, {255, 0, 0, 255}, {0, 0, 255, 0}, false, true);
  return a == b;
}
static_assert(blends_match_reference());

// evidence: witnesses (premultiply at alpha 0, 128, 255)
static_assert(premultiply({255, 128, 0, 255}) == 0xFFFF8000u);
static_assert(premultiply({255, 128, 0, 0}) == 0);
static_assert(premultiply({255, 255, 255, 128}) == 0x80808080u);

// evidence: witnesses (gradient endpoints exact; rectangles clip at every edge)
consteval bool canvas() {
  std::array<std::uint32_t, 4 * 3> px{};
  Canvas c{px, 4, 3};
  c.vertical_gradient(0, 0, 4, 3, {80, 80, 80, 128}, {0, 0, 0, 5});
  if (c.at(0, 0) != premultiply({80, 80, 80, 128}) || c.at(3, 2) != premultiply({0, 0, 0, 5})) return false;
  c.fill(-2, -2, 3, 3, {255, 0, 0, 255});  // only (0,0) is inside
  if (c.at(0, 0) != 0xFFFF0000u || c.at(1, 0) == 0xFFFF0000u || c.at(0, 1) == 0xFFFF0000u) return false;
  c.fill(3, 2, 10, 10, {0, 255, 0, 255});  // only (3,2)
  if (c.at(3, 2) != 0xFF00FF00u || c.at(2, 2) == 0xFF00FF00u) return false;
  nbar::text::Bitmap g{-1, 1, 2, 2, {255, 255, 255, 128}};  // straddles the left and top edges: only cell 3 lands
  c.glyph(g, 0, 0, {0, 0, 255, 255});
  return c.at(0, 0) == over(scaled(0xFF0000FFu, 128), 0xFFFF0000u);
}
static_assert(canvas());

}  // namespace
