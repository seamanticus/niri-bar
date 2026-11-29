#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "paint.hpp"
#include "style/css.hpp"
#include "text/library.hpp"
#include "text/markup.hpp"

// Attributed runs laid out into lines of glyphs, then drawn: the part of Pango the bar needs.
// Each run picks its own face (family, weight, italic) and size; lines share a baseline at
// the tallest ascent on them.
namespace nbar::draw {

struct Piece {
  text::Typeface* face;
  std::int32_t size;
  std::vector<text::Placed> glyphs;  // x relative to the piece
  std::int32_t x, width;             // in the line
  paint::Rgba fg;
  std::optional<paint::Rgba> bg;
  bool underline, strike;
};

struct Line {
  std::vector<Piece> pieces;
  std::int32_t width = 0, ascent = 0, descent = 0;
};

// base gives what runs leave unset; sizes are pixels at the drawing scale (base.font_size).
[[nodiscard]] inline std::vector<Line> lay_out(const std::vector<markup::Run>& runs, const style::Style& base,
                                               text::Library& fonts) {
  std::vector<Line> lines(1);
  auto* base_face = fonts.get(base.font_family, base.font_weight);
  const auto add_line_metrics = [&](Line& l, text::Typeface* f, std::int32_t size) {
    if (!f) return;
    l.ascent = std::max(l.ascent, f->ascent(size));
    l.descent = std::max(l.descent, f->descent(size));
  };
  for (const auto& r : runs) {
    const auto& a = r.attrs;
    const auto size = a.size.px(base.font_size);
    auto* face = fonts.get(a.family.value_or(base.font_family), a.weight.value_or(base.font_weight), a.italic.value_or(false));
    if (!face) face = base_face;
    auto fg = a.fg.value_or(base.color);
    if (a.fg_alpha) fg.a = *a.fg_alpha;
    std::optional<paint::Rgba> bg = a.bg;
    if (bg && a.bg_alpha) bg->a = *a.bg_alpha;
    std::string_view rest = r.text;
    while (true) {
      const auto nl = rest.find('\n');
      const auto part = rest.substr(0, nl);
      auto& line = lines.back();
      add_line_metrics(line, face, size);
      if (!part.empty() && face) {
        auto shaped = face->shape(part, size);
        line.pieces.push_back({face, size, std::move(shaped.glyphs), line.width, shaped.width, fg, bg, a.underline, a.strike});
        line.width += shaped.width;
      }
      if (nl == std::string_view::npos) break;
      rest.remove_prefix(nl + 1);
      lines.emplace_back();
    }
  }
  for (auto& l : lines)
    if (l.ascent == 0 && l.descent == 0) add_line_metrics(l, base_face, base.font_size);
  return lines;
}

[[nodiscard]] inline std::int32_t width_of(const std::vector<Line>& lines) {
  std::int32_t w = 0;
  for (const auto& l : lines) w = std::max(w, l.width);
  return w;
}

[[nodiscard]] inline std::int32_t height_of(const std::vector<Line>& lines) {
  std::int32_t h = 0;
  for (const auto& l : lines) h += l.ascent + l.descent;
  return h;
}

// Line by line from (x, top): backgrounds, glyphs, then underline and strikethrough at
// fractions of the size (Pango takes them from the font; these sit where fonts put them).
inline void paint_lines(paint::Canvas& c, const std::vector<Line>& lines, std::int32_t x, std::int32_t top) {
  std::int32_t y = top;
  for (const auto& l : lines) {
    const std::int32_t baseline = y + l.ascent;
    for (const auto& p : l.pieces)
      if (p.bg) c.blend(x + p.x, y, p.width, l.ascent + l.descent, *p.bg);
    for (const auto& p : l.pieces) {
      for (const auto& g : p.glyphs) c.glyph(p.face->glyph(g.glyph, p.size), x + p.x + g.x, baseline, p.fg);
      const std::int32_t thick = std::max(1, p.size / 14);
      if (p.underline) c.blend(x + p.x, baseline + std::max(1, p.size / 10), p.width, thick, p.fg);
      if (p.strike) c.blend(x + p.x, baseline - p.size * 3 / 10, p.width, thick, p.fg);
    }
    y += l.ascent + l.descent;
  }
}

}  // namespace nbar::draw
