#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <variant>
#include <vector>

#include "text/sfnt.hpp"

// TrueType (glyf) fonts: character to glyph, advance widths and outlines.
namespace nbar::text {

struct Point {
  std::int32_t x;
  std::int32_t y;
  bool on;  // on the curve; off-curve points are quadratic control points
  friend constexpr bool operator==(Point, Point) = default;
};

// Font units, y up. Contour i ends at points[ends[i]].
struct Outline {
  std::vector<Point> points;
  std::vector<std::uint32_t> ends;
  friend constexpr bool operator==(const Outline&, const Outline&) = default;
};

namespace detail {

// cmap format 4: parallel arrays of segment ends, starts, deltas and range offsets.
struct SegmentMap {
  Bytes t;

  [[nodiscard]] constexpr std::uint16_t lookup(char32_t c) const {
    if (c > 0xFFFF) return 0;
    const auto seg_x2 = u16(t, 6).value_or(0);
    const std::size_t ends = 14, starts = 16 + std::size_t{seg_x2}, deltas = starts + seg_x2,
                      ranges = deltas + seg_x2;
    const std::size_t segments = seg_x2 / 2u;
    std::size_t lo = 0, hi = segments;
    while (lo < hi) {
      const std::size_t mid = (lo + hi) / 2;
      if (u16(t, ends + 2 * mid).value_or(0) < c) lo = mid + 1;
      else hi = mid;
    }
    if (lo == segments) return 0;
    const auto start = u16(t, starts + 2 * lo);
    const auto delta = u16(t, deltas + 2 * lo);
    const auto range = u16(t, ranges + 2 * lo);
    if (!start || !delta || !range || c < *start) return 0;
    if (*range == 0) return static_cast<std::uint16_t>(c + *delta);
    // idRangeOffset is relative to its own position in the array.
    const auto g = u16(t, ranges + 2 * lo + *range + 2 * (c - *start)).value_or(0);
    return g == 0 ? std::uint16_t{0} : static_cast<std::uint16_t>(g + *delta);
  }
};

// cmap format 12: sorted groups {first char, last char, first glyph}.
struct GroupMap {
  Bytes t;

  [[nodiscard]] constexpr std::uint16_t lookup(char32_t c) const {
    const std::size_t groups = u32(t, 12).value_or(0);
    std::size_t lo = 0, hi = groups;
    while (lo < hi) {
      const std::size_t mid = (lo + hi) / 2;
      if (u32(t, 16 + 12 * mid + 4).value_or(0) < c) lo = mid + 1;
      else hi = mid;
    }
    if (lo == groups) return 0;
    const auto first = u32(t, 16 + 12 * lo);
    const auto glyph = u32(t, 16 + 12 * lo + 8);
    if (!first || !glyph || c < *first) return 0;
    const auto g = *glyph + (c - *first);
    return g > 0xFFFF ? std::uint16_t{0} : static_cast<std::uint16_t>(g);
  }
};

using CharMap = std::variant<SegmentMap, GroupMap>;

// Unicode subtables only (platform 0, or Windows BMP/full); format 12 wins over format 4.
[[nodiscard]] constexpr std::optional<CharMap> choose_cmap(Bytes cmap) {
  std::optional<CharMap> best;
  const auto count = u16(cmap, 2);
  if (!count) return std::nullopt;
  for (std::size_t i = 0; i < *count; ++i) {
    const auto platform = u16(cmap, 4 + 8 * i);
    const auto encoding = u16(cmap, 4 + 8 * i + 2);
    const auto offset = u32(cmap, 4 + 8 * i + 4);
    if (!platform || !encoding || !offset) return std::nullopt;
    if (!(*platform == 0 || (*platform == 3 && (*encoding == 1 || *encoding == 10)))) continue;
    const auto format = u16(cmap, *offset);
    if (format == 12) {
      const auto sub = u32(cmap, *offset + 4).and_then([&](std::uint32_t n) { return slice(cmap, *offset, n); });
      if (sub && fits(*sub, 16, 12 * std::size_t{u32(*sub, 12).value_or(0)})) return GroupMap{*sub};
    } else if (format == 4 && !best) {
      const auto sub = u16(cmap, *offset + 2).and_then([&](std::uint16_t n) { return slice(cmap, *offset, n); });
      if (sub && fits(*sub, 16, 4 * std::size_t{u16(*sub, 6).value_or(0)})) best = SegmentMap{*sub};
    }
  }
  return best;
}

}  // namespace detail

// A font file that passed the structural checks in parse(). It views the bytes, which
// the caller keeps alive.
class Font {
 public:
  [[nodiscard]] static constexpr std::optional<Font> parse(Bytes data) {
    if (u32(data, 0) != 0x00010000u && u32(data, 0) != tag("true")) return std::nullopt;  // rejects CFF ("OTTO")
    const auto head = table(data, tag("head"));
    const auto maxp = table(data, tag("maxp"));
    const auto hhea = table(data, tag("hhea"));
    const auto hmtx = table(data, tag("hmtx"));
    const auto loca = table(data, tag("loca"));
    const auto glyf = table(data, tag("glyf"));
    const auto cmap = table(data, tag("cmap")).and_then(detail::choose_cmap);
    if (!head || !maxp || !hhea || !hmtx || !loca || !glyf || !cmap) return std::nullopt;

    const auto upem = u16(*head, 18);
    const auto loca_format = i16(*head, 50);
    const auto glyphs = u16(*maxp, 4);
    const auto ascender = i16(*hhea, 4);
    const auto descender = i16(*hhea, 6);
    const auto hmetrics = u16(*hhea, 34);
    if (!upem || !loca_format || !glyphs || !ascender || !descender || !hmetrics) return std::nullopt;
    if (*upem == 0 || *glyphs == 0 || *hmetrics == 0 || *hmetrics > *glyphs) return std::nullopt;
    if (*loca_format != 0 && *loca_format != 1) return std::nullopt;
    const bool long_loca = *loca_format == 1;
    if (!fits(*hmtx, 0, 4 * std::size_t{*hmetrics})) return std::nullopt;
    if (!fits(*loca, 0, (long_loca ? 4u : 2u) * (std::size_t{*glyphs} + 1))) return std::nullopt;
    return Font{*cmap, *hmtx, *loca, *glyf, *upem, *glyphs, *hmetrics, *ascender, *descender, long_loca};
  }

  [[nodiscard]] constexpr std::uint16_t units_per_em() const { return upem_; }
  [[nodiscard]] constexpr std::int16_t ascender() const { return ascender_; }
  [[nodiscard]] constexpr std::int16_t descender() const { return descender_; }

  // 0 is .notdef, which is also the answer for an unmapped character.
  [[nodiscard]] constexpr std::uint16_t glyph(char32_t c) const {
    const auto g = cmap_.visit([c](const auto& m) { return m.lookup(c); });
    return g < glyphs_ ? g : std::uint16_t{0};
  }

  // Glyphs past the last long metric share its advance.
  [[nodiscard]] constexpr std::uint16_t advance(std::uint16_t glyph) const {
    const std::size_t i = glyph < hmetrics_ ? glyph : hmetrics_ - 1u;
    return u16(hmtx_, 4 * i).value_or(0);
  }

  // nullopt for an id past the end or a malformed glyph.
  [[nodiscard]] constexpr std::optional<Outline> outline(std::uint16_t glyph) const {
    Outline o;
    if (!append(o, glyph, 0, 0, 0)) return std::nullopt;
    return o;
  }

 private:
  constexpr Font(detail::CharMap cmap, Bytes hmtx, Bytes loca, Bytes glyf, std::uint16_t upem, std::uint16_t glyphs,
                 std::uint16_t hmetrics, std::int16_t ascender, std::int16_t descender, bool long_loca)
      : cmap_{cmap},
        hmtx_{hmtx},
        loca_{loca},
        glyf_{glyf},
        upem_{upem},
        glyphs_{glyphs},
        hmetrics_{hmetrics},
        ascender_{ascender},
        descender_{descender},
        long_loca_{long_loca} {}

  [[nodiscard]] constexpr std::optional<Bytes> glyph_data(std::uint16_t glyph) const {
    if (glyph >= glyphs_) return std::nullopt;
    const auto at = [this](std::size_t i) -> std::optional<std::size_t> {
      if (long_loca_) return u32(loca_, 4 * i);
      return u16(loca_, 2 * i).transform([](std::uint16_t half) { return 2 * std::size_t{half}; });
    };
    const auto begin = at(glyph);
    const auto end = at(glyph + 1u);
    if (!begin || !end || *end < *begin) return std::nullopt;
    return slice(glyf_, *begin, *end - *begin);
  }

  static constexpr int max_depth = 8;  // composite nesting; real fonts use 1 or 2

  [[nodiscard]] constexpr bool append(Outline& o, std::uint16_t glyph, std::int32_t dx, std::int32_t dy,
                                      int depth) const {
    const auto g = glyph_data(glyph);
    if (!g || depth > max_depth) return false;
    if (g->empty()) return true;  // no outline, e.g. space
    const auto contours = i16(*g, 0);
    if (!contours) return false;
    if (*contours < 0) return append_composite(o, *g, dx, dy, depth);
    return append_simple(o, *g, static_cast<std::size_t>(*contours), dx, dy);
  }

  // Flags (with repeat counts), then x deltas, then y deltas; each delta is a byte with a
  // sign bit, a word, or zero ("same as previous").
  [[nodiscard]] static constexpr bool append_simple(Outline& o, Bytes g, std::size_t contours, std::int32_t dx,
                                                    std::int32_t dy) {
    constexpr std::uint8_t on_curve = 0x01, x_byte = 0x02, y_byte = 0x04, repeat = 0x08, x_same = 0x10,
                           y_same = 0x20;
    const std::size_t base = o.points.size();
    std::size_t count = 0;
    for (std::size_t i = 0; i < contours; ++i) {
      const auto end = u16(g, 10 + 2 * i);
      if (!end || (i > 0 && *end < count)) return false;
      count = std::size_t{*end} + 1;
      o.ends.push_back(static_cast<std::uint32_t>(base + *end));
    }
    const auto instructions = u16(g, 10 + 2 * contours);
    if (!instructions) return false;
    std::size_t p = 12 + 2 * contours + *instructions;

    std::vector<std::uint8_t> flags;
    flags.reserve(count);
    while (flags.size() < count) {
      const auto f = u8(g, p++);
      if (!f) return false;
      std::size_t times = 1;
      if (*f & repeat) {
        const auto r = u8(g, p++);
        if (!r) return false;
        times += *r;
      }
      if (flags.size() + times > count) return false;
      flags.insert(flags.end(), times, *f);
    }

    const auto deltas = [&](std::uint8_t byte_bit, std::uint8_t same_bit, auto&& put) {
      std::int32_t v = 0;
      for (std::size_t i = 0; i < count; ++i) {
        if (flags[i] & byte_bit) {
          const auto d = u8(g, p++);
          if (!d) return false;
          v += flags[i] & same_bit ? *d : -std::int32_t{*d};
        } else if (!(flags[i] & same_bit)) {
          const auto d = i16(g, p);
          if (!d) return false;
          p += 2;
          v += *d;
        }
        put(i, v);
      }
      return true;
    };
    o.points.resize(base + count);
    if (!deltas(x_byte, x_same, [&](std::size_t i, std::int32_t x) {
          o.points[base + i] = {x + dx, 0, (flags[i] & on_curve) != 0};
        }))
      return false;
    return deltas(y_byte, y_same, [&](std::size_t i, std::int32_t y) { o.points[base + i].y = y + dy; });
  }

  // Components placed by x/y offset only. Scaled or point-matched components are
  // rejected: the fonts this bar targets do not use them.
  [[nodiscard]] constexpr bool append_composite(Outline& o, Bytes g, std::int32_t dx, std::int32_t dy,
                                                int depth) const {
    constexpr std::uint16_t words = 0x0001, xy_values = 0x0002, scale = 0x0008, more = 0x0020, xy_scale = 0x0040,
                            two_by_two = 0x0080;
    std::size_t p = 10;
    for (;;) {
      const auto flags = u16(g, p);
      const auto child = u16(g, p + 2);
      if (!flags || !child) return false;
      if (!(*flags & xy_values) || (*flags & (scale | xy_scale | two_by_two))) return false;
      std::optional<std::int32_t> ox, oy;
      if (*flags & words) {
        ox = i16(g, p + 4);
        oy = i16(g, p + 6);
        p += 8;
      } else {
        ox = i8(g, p + 4);
        oy = i8(g, p + 5);
        p += 6;
      }
      if (!ox || !oy || !append(o, *child, dx + *ox, dy + *oy, depth + 1)) return false;
      if (!(*flags & more)) return true;
    }
  }

  detail::CharMap cmap_;
  Bytes hmtx_, loca_, glyf_;
  std::uint16_t upem_, glyphs_, hmetrics_;
  std::int16_t ascender_, descender_;
  bool long_loca_;
};

}  // namespace nbar::text
