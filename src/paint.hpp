#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

#include "text/raster.hpp"

// Drawing into premultiplied ARGB8888 pixels (wl_shm's format), row 0 at the top.
namespace nbar::paint {

// Straight (not premultiplied) colour, as CSS writes it.
struct Rgba {
  std::uint8_t r, g, b, a;
  friend constexpr bool operator==(Rgba, Rgba) = default;
};

[[nodiscard]] constexpr std::uint32_t mul255(std::uint32_t x, std::uint32_t a) { return (x * a + 127) / 255; }

[[nodiscard]] constexpr std::uint32_t premultiply(Rgba c) {
  return std::uint32_t{c.a} << 24 | mul255(c.r, c.a) << 16 | mul255(c.g, c.a) << 8 | mul255(c.b, c.a);
}

// Porter-Duff "over" with src already premultiplied and scaled by coverage.
[[nodiscard]] constexpr std::uint32_t over(std::uint32_t src, std::uint32_t dst) {
  const std::uint32_t inv = 255 - (src >> 24);
  std::uint32_t out = 0;
  for (int s = 0; s < 32; s += 8) out |= std::min<std::uint32_t>(255, (src >> s & 0xFF) + mul255(dst >> s & 0xFF, inv)) << s;
  return out;
}

[[nodiscard]] constexpr std::uint32_t scaled(std::uint32_t premul, std::uint32_t coverage) {
  std::uint32_t out = 0;
  for (int s = 0; s < 32; s += 8) out |= mul255(premul >> s & 0xFF, coverage) << s;
  return out;
}

class Canvas {
 public:
  constexpr Canvas(std::span<std::uint32_t> px, std::int32_t width, std::int32_t height)
      : px_{px}, w_{width}, h_{height} {}

  [[nodiscard]] constexpr std::int32_t width() const { return w_; }
  [[nodiscard]] constexpr std::int32_t height() const { return h_; }
  [[nodiscard]] constexpr std::uint32_t at(std::int32_t x, std::int32_t y) const { return px_[index(x, y)]; }

  // Replaces pixels (no blending): the first layer of a frame.
  constexpr void fill(std::int32_t x, std::int32_t y, std::int32_t w, std::int32_t h, Rgba c) {
    const auto p = premultiply(c);
    for_each(x, y, w, h, [&](std::uint32_t& d, std::int32_t) { d = p; });
  }

  // Top-to-bottom linear gradient over the whole rectangle, replacing pixels.
  constexpr void vertical_gradient(std::int32_t x, std::int32_t y, std::int32_t w, std::int32_t h, Rgba top,
                                   Rgba bottom) {
    const auto lerp = [&](std::uint8_t a, std::uint8_t b, std::int32_t row) {
      const std::int32_t span = std::max(1, h - 1);
      return static_cast<std::uint8_t>((a * (span - row) + b * row + span / 2) / span);
    };
    for_each(x, y, w, h, [&](std::uint32_t& d, std::int32_t row) {
      d = premultiply({lerp(top.r, bottom.r, row), lerp(top.g, bottom.g, row), lerp(top.b, bottom.b, row),
                       lerp(top.a, bottom.a, row)});
    });
  }

  // Blends a linear gradient over the rectangle. vertical runs top to bottom, else left to right;
  // reverse swaps the ends.
  constexpr void blend_gradient(std::int32_t x, std::int32_t y, std::int32_t w, std::int32_t h, Rgba from, Rgba to,
                                bool vertical, bool reverse) {
    if (reverse) std::swap(from, to);
    const std::int32_t span = std::max(1, (vertical ? h : w) - 1);
    const auto lerp = [&](std::uint8_t a, std::uint8_t b, std::int32_t at) {
      return static_cast<std::uint8_t>((a * (span - at) + b * at + span / 2) / span);
    };
    for (std::int32_t row = std::max(0, -y); row < h && y + row < h_; ++row)
      for (std::int32_t col = std::max(0, -x); col < w && x + col < w_; ++col) {
        const std::int32_t at = std::min(vertical ? row : col, span);
        const Rgba c{lerp(from.r, to.r, at), lerp(from.g, to.g, at), lerp(from.b, to.b, at), lerp(from.a, to.a, at)};
        auto& d = px_[index(x + col, y + row)];
        d = over(premultiply(c), d);
      }
  }

  // Blends c over the rectangle.
  constexpr void blend(std::int32_t x, std::int32_t y, std::int32_t w, std::int32_t h, Rgba c) {
    const auto p = premultiply(c);
    for_each(x, y, w, h, [&](std::uint32_t& d, std::int32_t) { d = over(p, d); });
  }

  // A coverage bitmap in colour c with its origin (pen, baseline) at x, y.
  constexpr void glyph(const text::Bitmap& g, std::int32_t x, std::int32_t y, Rgba c) {
    const auto p = premultiply(c);
    for (std::int32_t row = 0; row < g.height; ++row) {
      const std::int32_t py = y - g.top + row;
      if (py < 0 || py >= h_) continue;
      for (std::int32_t col = 0; col < g.width; ++col) {
        const std::int32_t px = x + g.left + col;
        if (px < 0 || px >= w_) continue;
        const auto a = g.alpha[static_cast<std::size_t>(row * g.width + col)];
        if (a) px_[index(px, py)] = over(scaled(p, a), px_[index(px, py)]);
      }
    }
  }

 private:
  [[nodiscard]] constexpr std::size_t index(std::int32_t x, std::int32_t y) const {
    return static_cast<std::size_t>(y) * static_cast<std::size_t>(w_) + static_cast<std::size_t>(x);
  }

  // Clips to the canvas; f gets each pixel and its row within the rectangle.
  constexpr void for_each(std::int32_t x, std::int32_t y, std::int32_t w, std::int32_t h, auto&& f) {
    for (std::int32_t row = std::max(0, -y); row < h && y + row < h_; ++row)
      for (std::int32_t col = std::max(0, -x); col < w && x + col < w_; ++col) f(px_[index(x + col, y + row)], row);
  }

  std::span<std::uint32_t> px_;
  std::int32_t w_, h_;
};

}  // namespace nbar::paint
