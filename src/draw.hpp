#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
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

// A widget's border box: background colour, then the gradient, then the border. With a
// border-radius the corners are rounded and anti-aliased; a rounded border is drawn in the
// top edge's colour (CSS allows four, the styles this bar reads give one).
inline void draw_box(paint::Canvas& c, std::int32_t x0, std::int32_t y0, std::int32_t bw, std::int32_t bh,
                     const style::Style& s) {
  if (bw <= 0 || bh <= 0) return;
  const auto edge = [&](std::size_t side) { return s.border_color[side].value_or(s.color); };  // currentColor
  const auto& b = s.border_width;
  const auto d = s.background_image ? s.background_image->direction : style::Direction::to_bottom;
  const bool vertical = d == style::Direction::to_bottom || d == style::Direction::to_top;
  const bool reverse = d == style::Direction::to_top || d == style::Direction::to_left;
  if (s.border_radius <= 0) {
    c.blend(x0, y0, bw, bh, s.background);
    if (s.background_image)
      c.blend_gradient(x0, y0, bw, bh, s.background_image->from, s.background_image->to, vertical, reverse);
    const std::int32_t x1 = x0 + bw, y1 = y0 + bh;
    c.blend(x0, y0, bw, b.top, edge(0));
    c.blend(x1 - b.right, y0 + b.top, b.right, bh - b.top - b.bottom, edge(1));
    c.blend(x0, y1 - b.bottom, bw, b.bottom, edge(2));
    c.blend(x0, y0 + b.top, b.left, bh - b.top - b.bottom, edge(3));
    return;
  }
  const std::int32_t r = s.border_radius;
  const auto outer = [&](std::int32_t px, std::int32_t py) { return paint::rounded_coverage(px, py, x0, y0, bw, bh, r); };
  c.blend_masked(x0, y0, bw, bh, [&](std::int32_t, std::int32_t) { return s.background; }, outer);
  if (s.background_image) {
    const auto& g = *s.background_image;
    const std::int32_t span = std::max(1, (vertical ? bh : bw) - 1);
    const auto lerp = [&](std::uint8_t from, std::uint8_t to, std::int32_t at) {
      if (reverse) at = span - at;
      return static_cast<std::uint8_t>((from * (span - at) + to * at + span / 2) / span);
    };
    c.blend_masked(
        x0, y0, bw, bh,
        [&](std::int32_t row, std::int32_t col) {
          const std::int32_t at = std::min(vertical ? row : col, span);
          return paint::Rgba{lerp(g.from.r, g.to.r, at), lerp(g.from.g, g.to.g, at), lerp(g.from.b, g.to.b, at),
                             lerp(g.from.a, g.to.a, at)};
        },
        outer);
  }
  const std::int32_t inset = std::max({b.top, b.right, b.bottom, b.left});
  if (inset == 0) return;
  const auto ring = [&](std::int32_t px, std::int32_t py) {
    const auto o = outer(px, py);
    const auto i = paint::rounded_coverage(px, py, x0 + b.left, y0 + b.top, bw - b.left - b.right, bh - b.top - b.bottom,
                                           std::max(0, r - inset));
    return o > i ? o - i : 0u;
  };
  c.blend_masked(x0, y0, bw, bh, [&](std::int32_t, std::int32_t) { return edge(0); }, ring);
}

inline void paint_widget(paint::Canvas& c, const layout::Widget& w, std::int32_t height, text::Library& fonts) {
  if (w.hidden) return;
  const auto& s = w.style;
  const std::int32_t x0 = w.x + s.margin.left, x1 = w.x + w.width - s.margin.right;
  const std::int32_t y0 = s.margin.top, y1 = height - s.margin.bottom;
  draw_box(c, x0, y0, x1 - x0, y1 - y0, s);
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

// A tooltip: the tooltip node's box around its label's lines. Waybar's nodes are
// tooltip > label; both are styled by the sheet.
struct TooltipStyle {
  style::Style box, label;
};

[[nodiscard]] inline TooltipStyle tooltip_style(const style::Stylesheet& sheet) {
  const std::array tip{style::Node{"tooltip", "", {}}};
  const std::array label{style::Node{"tooltip", "", {}}, style::Node{"label", "", {}}};
  return {sheet.computed(tip), sheet.computed(label)};
}

[[nodiscard]] inline std::vector<std::string_view> lines_of(std::string_view text) {
  std::vector<std::string_view> out;
  while (true) {
    const auto nl = text.find('\n');
    out.push_back(text.substr(0, nl));
    if (nl == text.npos) return out;
    text.remove_prefix(nl + 1);
  }
}

// Everything around the text: padding, border and margin of both nodes, on one axis.
[[nodiscard]] constexpr std::int32_t tooltip_chrome(const style::Style& s, bool vertical) {
  const auto sum = [&](const style::Edges& e) { return vertical ? e.top + e.bottom : e.left + e.right; };
  return sum(s.padding) + sum(s.border_width) + sum(s.margin);
}

// The tooltip's size in pixels at style scale s (logical when s is 120).
[[nodiscard]] inline std::pair<std::int32_t, std::int32_t> tooltip_size(std::string_view text, const TooltipStyle& st,
                                                                        std::uint32_t scale120, text::Library& fonts) {
  auto* face = fonts.get(st.label.font_family, st.label.font_weight);
  if (!face) return {0, 0};
  const auto size = px(st.label.font_size, scale120);
  std::int32_t w = 0, lines = 0;
  for (const auto line : lines_of(text)) w = std::max(w, face->shape(line, size).width), ++lines;
  const std::int32_t h = lines * (face->ascent(size) + face->descent(size));
  const auto chrome = [&](bool v) { return px(tooltip_chrome(st.box, v), scale120) + px(tooltip_chrome(st.label, v), scale120); };
  return {w + chrome(false), h + chrome(true)};
}

inline void draw_tooltip(paint::Canvas& c, std::string_view text, const TooltipStyle& st, std::uint32_t scale120,
                         text::Library& fonts) {
  c.fill(0, 0, c.width(), c.height(), {0, 0, 0, 0});
  auto box = st.box, label = st.label;
  for (auto* s : {&box, &label}) {
    s->margin = px(s->margin, scale120), s->padding = px(s->padding, scale120);
    s->border_width = px(s->border_width, scale120), s->border_radius = px(s->border_radius, scale120);
  }
  const auto& m = box.margin;
  draw_box(c, m.left, m.top, c.width() - m.left - m.right, c.height() - m.top - m.bottom, box);
  auto* face = fonts.get(label.font_family, label.font_weight);
  if (!face) return;
  const auto size = px(label.font_size, scale120);
  const std::int32_t line_h = face->ascent(size) + face->descent(size);
  const std::int32_t x = m.left + box.border_width.left + box.padding.left + label.margin.left + label.border_width.left +
                         label.padding.left;
  std::int32_t baseline = m.top + box.border_width.top + box.padding.top + label.margin.top + label.border_width.top +
                          label.padding.top + face->ascent(size);
  for (const auto line : lines_of(text)) {
    for (const auto& g : face->shape(line, size).glyphs) c.glyph(face->glyph(g.glyph, size), x + g.x, baseline, label.color);
    baseline += line_h;
  }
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
