// Compile-time checks of the pixel operations.

#include <array>
#include <cstdint>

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
