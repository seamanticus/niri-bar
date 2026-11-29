#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "layout.hpp"
#include "paint.hpp"
#include "style/css.hpp"
#include "text/library.hpp"

// Turns a laid-out widget tree into pixels at one output's scale.
namespace nbar::draw {

// Logical to buffer pixels, rounded half up (scale120 is the scale times 120).
[[nodiscard]] constexpr std::int32_t px(std::int32_t logical, std::uint32_t scale120) {
  const std::int64_t v = std::int64_t{logical} * scale120;
  return static_cast<std::int32_t>(v >= 0 ? (v + 60) / 120 : -((-v + 60) / 120));
}

[[nodiscard]] constexpr style::Edges px(style::Edges e, std::uint32_t s) {
  return {px(e.top, s), px(e.right, s), px(e.bottom, s), px(e.left, s)};
}

// Every length of every widget in buffer pixels, so layout and drawing agree to the pixel.
constexpr void to_buffer(layout::Widget& w, std::uint32_t s) {
  auto& st = w.style;
  st.margin = px(st.margin, s), st.padding = px(st.padding, s), st.border_width = px(st.border_width, s);
  st.border_radius = px(st.border_radius, s), st.min_width = px(st.min_width, s), st.font_size = px(st.font_size, s);
  for (auto& c : w.children) to_buffer(c, s);
}

// Text widths at each label's own font, for layout::measure.
inline void measure_text(layout::Widget& w, text::Library& fonts) {
  if (w.element == "label") {
    const auto* face = fonts.get(w.style.font_family, w.style.font_weight);
    w.text_width = face ? face->shape(w.text, w.style.font_size).width : 0;
  }
  for (auto& c : w.children) measure_text(c, fonts);
}

inline void paint_widget(paint::Canvas& c, const layout::Widget& w, std::int32_t height, text::Library& fonts) {
  if (w.hidden) return;
  const auto& s = w.style;
  const std::int32_t x0 = w.x + s.margin.left, x1 = w.x + w.width - s.margin.right;
  const std::int32_t y0 = s.margin.top, y1 = height - s.margin.bottom;
  const std::int32_t bw = x1 - x0, bh = y1 - y0;
  if (bw > 0 && bh > 0) {
    c.blend(x0, y0, bw, bh, s.background);
    if (s.background_image) {
      const auto d = s.background_image->direction;
      const bool vertical = d == style::Direction::to_bottom || d == style::Direction::to_top;
      const bool reverse = d == style::Direction::to_top || d == style::Direction::to_left;
      c.blend_gradient(x0, y0, bw, bh, s.background_image->from, s.background_image->to, vertical, reverse);
    }
    // CSS draws an unset border colour in the text colour (currentColor).
    const auto edge = [&](std::size_t side) { return s.border_color[side].value_or(s.color); };
    const auto& b = s.border_width;
    c.blend(x0, y0, bw, b.top, edge(0));
    c.blend(x1 - b.right, y0 + b.top, b.right, bh - b.top - b.bottom, edge(1));
    c.blend(x0, y1 - b.bottom, bw, b.bottom, edge(2));
    c.blend(x0, y0 + b.top, b.left, bh - b.top - b.bottom, edge(3));
  }
  if (w.element == "label") {
    auto* face = fonts.get(s.font_family, s.font_weight);
    if (!face) return;
    const std::int32_t size = s.font_size;
    const std::int32_t top = y0 + s.border_width.top + s.padding.top;
    const std::int32_t bottom = y1 - s.border_width.bottom - s.padding.bottom;
    const std::int32_t ascent = face->ascent(size), descent = face->descent(size);
    const std::int32_t baseline = top + (bottom - top - ascent - descent) / 2 + ascent;
    std::int32_t x = x0 + s.border_width.left + s.padding.left;
    x += (std::max(w.text_width, s.min_width) - w.text_width) / 2;
    const auto run = face->shape(w.text, size);
    for (const auto& g : run.glyphs) c.glyph(face->glyph(g.glyph, size), x + g.x, baseline, s.color);
    return;
  }
  for (const auto& child : w.children) paint_widget(c, child, height, fonts);
}

// Draws the tree (already cascaded, in logical pixels) into a cleared canvas, and returns it
// laid out in buffer pixels so clicks can be matched to what was drawn.
inline layout::Widget frame(paint::Canvas& c, layout::Widget root, std::uint32_t scale120, std::int32_t spacing,
                            bool fixed_center, text::Library& fonts) {
  c.fill(0, 0, c.width(), c.height(), {0, 0, 0, 0});
  to_buffer(root, scale120);
  measure_text(root, fonts);
  layout::layout(root, c.width(), px(spacing, scale120), fixed_center);
  // The window draws across the whole surface; its own margin is the gap around the sections.
  layout::Widget window = root;
  window.children.clear();
  window.element = "box";
  window.style.margin = {};
  window.x = 0, window.width = c.width();
  paint_widget(c, window, c.height(), fonts);
  for (const auto& section : root.children) paint_widget(c, section, c.height(), fonts);
  return root;
}

// The height a bar needs for its text when the config sets none: the tallest label's line
// plus its vertical box, in logical pixels.
[[nodiscard]] inline std::int32_t natural_height(const layout::Widget& w, text::Library& fonts) {
  std::int32_t h = 0;
  const auto& s = w.style;
  const std::int32_t chrome = s.margin.top + s.margin.bottom + s.border_width.top + s.border_width.bottom +
                              s.padding.top + s.padding.bottom;
  if (w.element == "label") {
    if (const auto* face = fonts.get(s.font_family, s.font_weight))
      h = face->ascent(s.font_size) + face->descent(s.font_size);
  }
  for (const auto& c : w.children) h = std::max(h, natural_height(c, fonts));
  return h + chrome;
}

}  // namespace nbar::draw
