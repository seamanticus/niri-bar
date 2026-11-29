// Compile-time checks of the TrueType reader and rasteriser against fontTools, via
// tests/text_fixture.hpp (regenerate with tools/text_fixture.py). Compiling is the test.

#include <array>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string_view>
#include <vector>

#include "text/font.hpp"
#include "text/face.hpp"
#include "text/raster.hpp"
#include "text/utf8.hpp"
#include "text_fixture.hpp"

namespace {

using namespace nbar;

constexpr std::optional<text::Font> fixture_font() { return text::Font::parse(fixture::font); }

// evidence: witnesses (fixture glyphs: simple, curved, five contours, composite, empty, cmap 4 and 12)
static_assert(fixture_font().has_value());
static_assert(fixture_font()->units_per_em() == fixture::units_per_em);

constexpr bool glyph_ids_and_advances_match() {
  const auto f = fixture_font();
  if (!f) return false;
  for (const auto& g : fixture::glyphs)
    if (f->glyph(g.codepoint) != g.id || f->advance(g.id) != g.advance) return false;
  for (const char32_t c : fixture::unmapped)
    if (f->glyph(c) != 0) return false;
  return true;
}
static_assert(glyph_ids_and_advances_match());

constexpr bool outlines_match() {
  const auto f = fixture_font();
  if (!f) return false;
  for (const auto& g : fixture::glyphs) {
    const auto o = f->outline(g.id);
    if (!o || o->points.size() != g.points.size() || o->ends.size() != g.ends.size()) return false;
    for (std::size_t i = 0; i < g.points.size(); ++i)
      if (o->points[i] != text::Point{g.points[i].x, g.points[i].y, g.points[i].on}) return false;
    for (std::size_t i = 0; i < g.ends.size(); ++i)
      if (o->ends[i] != g.ends[i]) return false;
  }
  return true;
}
static_assert(outlines_match());

// Largest per-pixel difference from the reference, or 256 when the bitmaps differ in shape.
constexpr int raster_max_difference() {
  const auto f = fixture_font();
  if (!f) return 256;
  int worst = 0;
  for (const auto& g : fixture::glyphs) {
    const auto o = f->outline(g.id);
    if (!o) return 256;
    const auto b = text::rasterize(*o, fixture::px, f->units_per_em());
    if (b.left != g.left || b.top != g.top || b.width != g.width || b.height != g.height ||
        b.alpha.size() != g.alpha.size())
      return 256;
    for (std::size_t i = 0; i < g.alpha.size(); ++i) worst = std::max(worst, std::abs(b.alpha[i] - g.alpha[i]));
  }
  return worst;
}
// The reference samples 64 rows per pixel and flattens finer; measured agreement is 2/255.
static_assert(raster_max_difference() <= 2);

// evidence: witnesses (rejected inputs: empty, truncated directory, truncated tables, CFF, bad loca format)
static_assert(!text::Font::parse({}).has_value());
static_assert(!text::Font::parse(std::span{fixture::font}.first(11)).has_value());
static_assert(!text::Font::parse(std::span{fixture::font}.first(fixture::font.size() / 2)).has_value());

// Copies go into a std::vector: GCC 16 lets writes to a copy of this large constexpr
// std::array leak into the original, which corrupts every later check in the file.
constexpr std::vector<std::uint8_t> font_copy() { return {fixture::font.begin(), fixture::font.end()}; }

// Overwrites a big-endian u16 field of one table and reports whether parse() rejects the result.
constexpr bool rejected_with(std::uint32_t table, std::size_t field, std::uint16_t value) {
  const auto t = text::table(fixture::font, table);
  if (!t) return false;
  auto copy = font_copy();
  const auto at = static_cast<std::size_t>(t->data() - fixture::font.data()) + field;
  copy[at] = static_cast<std::uint8_t>(value >> 8);
  copy[at + 1] = static_cast<std::uint8_t>(value);
  return !text::Font::parse(copy).has_value();
}
static_assert(rejected_with(text::tag("head"), 18, 0));  // unitsPerEm
static_assert(rejected_with(text::tag("head"), 50, 2));  // indexToLocFormat
static_assert(rejected_with(text::tag("hhea"), 34, 0));  // numberOfHMetrics

constexpr bool cff_rejected() {
  auto copy = font_copy();
  copy[0] = 'O', copy[1] = 'T', copy[2] = 'T', copy[3] = 'O';
  return !text::Font::parse(copy).has_value();
}
static_assert(cff_rejected());
static_assert(text::Font::parse(fixture::font).has_value());  // the fixture itself is untouched

// evidence: witnesses (glyph ids: .notdef and the last glyph draw, past the end is rejected and shares the last advance)
static_assert(fixture_font()->outline(0).has_value());
static_assert(fixture_font()->outline(fixture::glyph_count - 1).has_value());
static_assert(!fixture_font()->outline(fixture::glyph_count).has_value());
static_assert(!fixture_font()->outline(0xFFFF).has_value());
static_assert(fixture_font()->advance(0xFFFF) == fixture_font()->advance(fixture::glyph_count - 1));

constexpr bool decodes(std::string_view in, std::u32string_view want) {
  const auto got = text::decode_utf8(in);
  return std::u32string_view{got.data(), got.size()} == want;
}

// evidence: witnesses (each length, its bounds, and every rejected class)
static_assert(decodes("", U""));
static_assert(decodes("A\x7F", U"A\x7F"));
static_assert(decodes("\u00B0\u07FF", U"\u00B0\u07FF"));
static_assert(decodes("\u0800\uE38D\uFFFF", U"\u0800\uE38D\uFFFF"));
static_assert(decodes("\U00010000\U000F0079\U0010FFFF", U"\U00010000\U000F0079\U0010FFFF"));
static_assert(decodes("\xC0\x80", U"\uFFFD\uFFFD"));                 // overlong NUL
static_assert(decodes("\xE0\x9F\xBF", U"\uFFFD\uFFFD\uFFFD"));         // overlong U+07FF
static_assert(decodes("\xED\xA0\x80", U"\uFFFD\uFFFD\uFFFD"));         // surrogate U+D800
static_assert(decodes("\xF4\x90\x80\x80", U"\uFFFD\uFFFD\uFFFD\uFFFD"));  // U+110000
static_assert(decodes("\xE2\x82", U"\uFFFD\uFFFD"));                 // truncated at the end
static_assert(decodes("\xE2" "A", U"\uFFFDA"));                 // truncated mid-string
static_assert(decodes("\x80\xFF", U"\uFFFD\uFFFD"));                 // stray continuation, invalid lead

constexpr std::optional<text::Face> fixture_face() {
  return text::describe([](std::size_t offset, std::size_t length) -> std::optional<std::vector<std::uint8_t>> {
    if (offset > fixture::font.size() || fixture::font.size() - offset < length) return std::nullopt;
    return std::vector<std::uint8_t>(fixture::font.begin() + static_cast<std::ptrdiff_t>(offset),
                                     fixture::font.begin() + static_cast<std::ptrdiff_t>(offset + length));
  });
}

// evidence: witnesses (both family names, lowercased; weight and upright from OS/2)
constexpr bool fixture_face_read() {
  auto f = fixture_face();
  // The vector spelled out: braced string literals would pick its (first, last) iterator constructor.
  text::Face want{std::vector<std::string>{std::string{"jetbrainsmono nfp"}, std::string{"jetbrainsmono nerd font propo"}},
                  400, false};
  return f == want;
}
static_assert(fixture_face_read());

// The JetBrains Mono Propo family as installed, plus a second family.
constexpr std::vector<text::Face> installed() {
  std::vector<text::Face> f;
  for (const int w : {100, 200, 300, 400}) f.push_back({{"jbm"}, static_cast<std::uint16_t>(w), false});
  f.push_back({{"jbm"}, 400, true});
  f.push_back({{"jbm"}, 700, false});
  f.push_back({{"jbm"}, 800, false});
  f.push_back({{"other"}, 900, false});
  return f;
}
constexpr std::vector<text::Face> sparse() { return {{{"s"}, 300, false}, {{"s"}, 600, false}, {{"s"}, 450, true}}; }

// evidence: witnesses (CSS weight matching: exact, each search direction, case, italic avoided, missing family)
static_assert(text::pick(installed(), "JBM", 300) == 2);
static_assert(text::pick(installed(), "jbm", 900) == 6);   // nothing heavier: the heaviest lighter one
static_assert(text::pick(installed(), "jbm", 400) == 3);   // upright beats the italic 400
static_assert(text::pick(installed(), "jbm", 450) == 3);   // nothing in 450..500: lighter first
static_assert(text::pick(installed(), "jbm", 250) == 1);   // below 400: lighter first
static_assert(text::pick(installed(), "jbm", 600) == 5);   // above 500: heavier first
static_assert(text::pick(installed(), "jbm", 50) == 0);    // nothing lighter: the lightest heavier one
static_assert(text::pick(sparse(), "s", 450) == 0);        // the italic exact match loses to upright faces
static_assert(text::pick(sparse(), "s", 500) == 0);        // 500 searches lighter before heavier
static_assert(text::pick(installed(), "missing", 400) == std::nullopt);
static_assert(text::pick(std::vector<text::Face>{{{"i"}, 400, true}}, "i", 700) == 0);  // only italic: used
// evidence: witnesses (italic asked: the italic face wins; none: the upright ones are used)
static_assert(text::pick(installed(), "jbm", 400, true) == 4 && text::pick(installed(), "jbm", 700, true) == 4 &&
              text::pick(sparse(), "s", 600, true) == 2);

}  // namespace
