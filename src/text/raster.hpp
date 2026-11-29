#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <utility>
#include <vector>

#include "text/font.hpp"

// Anti-aliased coverage from an outline: exact signed area per pixel, accumulated along
// each row (the font-rs / stb_truetype v2 method), quadratics flattened to 1/128 px.
namespace nbar::text {

struct Bitmap {
  std::int32_t left;  // columns from the pen position to column 0
  std::int32_t top;   // rows from the baseline up to row 0
  std::int32_t width;
  std::int32_t height;
  std::vector<std::uint8_t> alpha;  // width * height, row 0 at the top
  friend constexpr bool operator==(const Bitmap&, const Bitmap&) = default;
};

namespace detail {

[[nodiscard]] constexpr std::int64_t floor_div(std::int64_t a, std::int64_t b) {
  return a / b - (a % b != 0 && (a < 0) != (b < 0));
}

[[nodiscard]] constexpr std::int64_t ceil_div(std::int64_t a, std::int64_t b) { return -floor_div(-a, b); }

struct Vec {
  float x;
  float y;
};

class Accumulator {
 public:
  constexpr Accumulator(std::int32_t width, std::int32_t height)
      : stride_{static_cast<std::size_t>(width) + 2},
        width_{width},
        height_{height},
        cells_(stride_ * static_cast<std::size_t>(height), 0.0f) {}

  // Each crossed row gets the edge's signed area: the part of a cell left of the edge
  // goes into that cell, the rest is carried to the next one.
  constexpr void line(Vec p0, Vec p1) {
    if (p0.y == p1.y) return;
    const float dir = p0.y < p1.y ? 1.0f : -1.0f;
    if (p0.y > p1.y) std::swap(p0, p1);
    const float dxdy = (p1.x - p0.x) / (p1.y - p0.y);
    const float w = static_cast<float>(width_);
    float x = p0.x;
    const auto row_end = std::min(height_, static_cast<std::int32_t>(std::ceil(p1.y)));
    for (auto row = std::max(0, static_cast<std::int32_t>(std::floor(p0.y))); row < row_end; ++row) {
      const float top = static_cast<float>(row);
      const float dy = std::min(top + 1.0f, p1.y) - std::max(top, p0.y);
      const float x_next = x + dxdy * dy;
      const float d = dy * dir;
      // Rounding can step a hair outside [0, width]; the true edge cannot.
      const float x0 = std::clamp(std::min(x, x_next), 0.0f, w);
      const float x1 = std::clamp(std::max(x, x_next), 0.0f, w);
      const float x0_floor = std::floor(x0);
      const auto i0 = static_cast<std::int32_t>(x0_floor);
      const auto i1 = static_cast<std::int32_t>(std::ceil(x1));
      if (i1 <= i0 + 1) {
        const float mid = 0.5f * (x0 + x1) - x0_floor;
        add(row, i0, d - d * mid);
        add(row, i0 + 1, d * mid);
      } else {
        const float s = 1.0f / (x1 - x0);
        const float f0 = x0 - x0_floor;
        const float a0 = 0.5f * s * (1.0f - f0) * (1.0f - f0);
        const float f1 = x1 - static_cast<float>(i1) + 1.0f;
        const float am = 0.5f * s * f1 * f1;
        add(row, i0, d * a0);
        if (i1 == i0 + 2) {
          add(row, i0 + 1, d * (1.0f - a0 - am));
        } else {
          const float a1 = s * (1.5f - f0);
          add(row, i0 + 1, d * (a1 - a0));
          for (auto i = i0 + 2; i < i1 - 1; ++i) add(row, i, d * s);
          const float a2 = a1 + static_cast<float>(i1 - i0 - 3) * s;
          add(row, i1 - 1, d * (1.0f - a2 - am));
        }
        add(row, i1, d * am);
      }
      x = x_next;
    }
  }

  [[nodiscard]] constexpr std::vector<std::uint8_t> coverage() const {
    std::vector<std::uint8_t> out;
    out.reserve(static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_));
    for (std::size_t row = 0; row < static_cast<std::size_t>(height_); ++row) {
      float acc = 0.0f;
      for (std::size_t col = 0; col < static_cast<std::size_t>(width_); ++col) {
        acc += cells_[row * stride_ + col];
        out.push_back(static_cast<std::uint8_t>(std::min(std::abs(acc), 1.0f) * 255.0f + 0.5f));
      }
    }
    return out;
  }

 private:
  constexpr void add(std::int32_t row, std::int32_t col, float v) {
    // The clamps in line() keep col within [0, width + 1]; anything else is a bug.
    if (row < 0 || row >= height_ || col < 0 || col > width_ + 1) std::terminate();
    cells_[static_cast<std::size_t>(row) * stride_ + static_cast<std::size_t>(col)] += v;
  }

  std::size_t stride_;  // two spare cells catch what the last column carries
  std::int32_t width_, height_;
  std::vector<float> cells_;
};

// Uniform steps so the chord strays at most 1/128 px: |p0 - 2c + p2| / (4 n^2) <= 1/128.
constexpr void quad(Accumulator& acc, Vec p0, Vec c, Vec p2) {
  const float ddx = p0.x - 2.0f * c.x + p2.x, ddy = p0.y - 2.0f * c.y + p2.y;
  const float dd2 = ddx * ddx + ddy * ddy;
  int n = 1;
  while (n < 64 && static_cast<float>(n * n * n * n) < 1024.0f * dd2) ++n;
  Vec prev = p0;
  for (int i = 1; i <= n; ++i) {
    const float t = static_cast<float>(i) / static_cast<float>(n), u = 1.0f - t;
    const Vec q{u * u * p0.x + 2.0f * u * t * c.x + t * t * p2.x, u * u * p0.y + 2.0f * u * t * c.y + t * t * p2.y};
    acc.line(prev, q);
    prev = q;
  }
}

}  // namespace detail

// px is the em size in pixels. Bounds come from the points (control points included),
// computed in integers so they agree exactly with any other implementation.
[[nodiscard]] constexpr Bitmap rasterize(const Outline& o, std::int32_t px, std::uint16_t units_per_em) {
  if (o.points.empty() || px <= 0 || units_per_em == 0) return {0, 0, 0, 0, {}};
  const auto [xmin, xmax] = std::ranges::minmax(o.points, {}, &Point::x);
  const auto [ymin, ymax] = std::ranges::minmax(o.points, {}, &Point::y);
  const std::int64_t s = px, u = units_per_em;
  const auto left = detail::floor_div(xmin.x * s, u), right = detail::ceil_div(xmax.x * s, u);
  const auto top = detail::ceil_div(ymax.y * s, u), bottom = detail::floor_div(ymin.y * s, u);
  const auto width = static_cast<std::int32_t>(right - left), height = static_cast<std::int32_t>(top - bottom);

  // Exact integer numerators, so a point on a pixel boundary lands exactly on it.
  const auto to_px = [&](Point p) {
    return detail::Vec{static_cast<float>(p.x * s - left * u) / static_cast<float>(u),
                       static_cast<float>(top * u - p.y * s) / static_cast<float>(u)};
  };
  const auto mid = [](detail::Vec a, detail::Vec b) { return detail::Vec{(a.x + b.x) / 2, (a.y + b.y) / 2}; };

  detail::Accumulator acc{width, height};
  std::size_t first = 0;
  for (const std::uint32_t last : o.ends) {
    if (last < first || last >= o.points.size()) return {0, 0, 0, 0, {}};
    const std::size_t n = last - first + 1;
    const auto at = [&](std::size_t k) { return o.points[first + k % n]; };

    // Start on an on-curve point; a contour of control points only starts between two.
    std::size_t start = 0;
    while (start < n && !at(start).on) ++start;
    const bool all_off = start == n;
    const detail::Vec origin = all_off ? mid(to_px(at(n - 1)), to_px(at(0))) : to_px(at(start));
    if (all_off) start = n - 1;

    detail::Vec pen = origin;
    // A flag beside an always-initialised value: std::optional here trips GCC 16's -Wmaybe-uninitialized at -O2.
    detail::Vec ctrl{0, 0};
    bool has_ctrl = false;
    for (std::size_t k = 1; k < n + (all_off ? 1u : 0u); ++k) {
      const Point p = at(start + k);
      const detail::Vec v = to_px(p);
      if (p.on) {
        if (has_ctrl) detail::quad(acc, pen, ctrl, v);
        else acc.line(pen, v);
        pen = v;
        has_ctrl = false;
      } else if (has_ctrl) {
        const detail::Vec m = mid(ctrl, v);
        detail::quad(acc, pen, ctrl, m);
        pen = m;
        ctrl = v;
      } else {
        ctrl = v;
        has_ctrl = true;
      }
    }
    if (has_ctrl) detail::quad(acc, pen, ctrl, origin);
    else acc.line(pen, origin);
    first = last + 1;
  }
  return {static_cast<std::int32_t>(left), static_cast<std::int32_t>(top), width, height, acc.coverage()};
}

}  // namespace nbar::text
