#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "bytes.hpp"
#include "text/sfnt.hpp"

// What a font file is, read from its name and OS/2 tables without loading its outlines,
// and CSS's rule for choosing among the weights of a family.
namespace nbar::text {

struct Face {
  std::vector<std::string> families;  // every family name the file gives (name IDs 1 and 16), lowercased
  std::uint16_t weight = 400;
  bool italic = false;
  friend constexpr bool operator==(const Face&, const Face&) = default;
};

[[nodiscard]] constexpr std::string lowercase(std::string_view s) {
  std::string out{s};
  for (auto& c : out)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return out;
}

namespace detail {

// UTF-16BE to UTF-8; unpaired surrogates become U+FFFD.
[[nodiscard]] constexpr std::string utf16be(Bytes b) {
  std::string out;
  const auto put = [&](char32_t c) {
    const auto x = [&](std::uint32_t v) { out.push_back(static_cast<char>(v)); };
    if (c < 0x80) x(c);
    else if (c < 0x800) x(0xC0 | c >> 6), x(0x80 | (c & 0x3F));
    else if (c < 0x10000) x(0xE0 | c >> 12), x(0x80 | (c >> 6 & 0x3F)), x(0x80 | (c & 0x3F));
    else x(0xF0 | c >> 18), x(0x80 | (c >> 12 & 0x3F)), x(0x80 | (c >> 6 & 0x3F)), x(0x80 | (c & 0x3F));
  };
  for (std::size_t i = 0; i + 1 < b.size(); i += 2) {
    const char32_t u = static_cast<char32_t>(b[i] << 8 | b[i + 1]);
    if (u >= 0xD800 && u < 0xDC00 && i + 3 < b.size()) {
      const char32_t lo = static_cast<char32_t>(b[i + 2] << 8 | b[i + 3]);
      if (lo >= 0xDC00 && lo < 0xE000) {
        put(0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00));
        i += 2;
        continue;
      }
    }
    put(u >= 0xD800 && u < 0xE000 ? U'\uFFFD' : u);
  }
  return out;
}

}  // namespace detail

// fetch(offset, length) returns those bytes of the file, or nullopt past its end, so only
// the directory and two small tables are read. nullopt for anything but a TrueType font.
template <class Fetch>
[[nodiscard]] constexpr std::optional<Face> describe(Fetch&& fetch) {
  const auto head = fetch(0, 12);
  if (!head) return std::nullopt;
  const auto version = u32(*head, 0);
  const auto count = u16(*head, 4);
  if (!count || (version != 0x00010000u && version != tag("true"))) return std::nullopt;
  const auto dir = fetch(12, 16 * std::size_t{*count});
  if (!dir) return std::nullopt;
  std::optional<std::vector<std::uint8_t>> name, os2;
  for (std::size_t i = 0; i < *count; ++i) {
    const auto t = u32(*dir, 16 * i);
    const auto offset = u32(*dir, 16 * i + 8);
    const auto length = u32(*dir, 16 * i + 12);
    if (!t || !offset || !length) return std::nullopt;
    if (*length > 1 << 20) continue;  // no name or OS/2 table is this large
    if (*t == tag("name")) name = fetch(*offset, *length);
    else if (*t == tag("OS/2")) os2 = fetch(*offset, *length);
  }
  if (!name) return std::nullopt;

  Face face;
  const auto records = u16(*name, 2);
  const auto strings = u16(*name, 4);
  if (!records || !strings) return std::nullopt;
  for (std::size_t i = 0; i < *records; ++i) {
    const std::size_t r = 6 + 12 * i;
    const auto platform = u16(*name, r);
    const auto id = u16(*name, r + 6);
    const auto len = u16(*name, r + 8);
    const auto off = u16(*name, r + 10);
    if (!platform || !id || !len || !off) return std::nullopt;
    if (*id != 1 && *id != 16) continue;
    const auto text = slice(*name, std::size_t{*strings} + *off, *len);
    if (!text) continue;
    std::string family;
    if (*platform == 0 || *platform == 3) family = detail::utf16be(*text);
    else if (*platform == 1) family.assign(text->begin(), text->end());  // Mac Roman; family names are ASCII
    else continue;
    family = lowercase(family);
    if (!family.empty() && std::ranges::find(face.families, family) == face.families.end())
      face.families.push_back(std::move(family));
  }
  if (face.families.empty()) return std::nullopt;
  if (os2) {
    face.weight = std::clamp<std::uint16_t>(u16(*os2, 4).value_or(400), 1, 1000);
    face.italic = (u16(*os2, 62).value_or(0) & 1) != 0;
  }
  return face;
}

// CSS Fonts 4, font-weight matching: the exact weight, else for 400..500 the next heavier
// up to 500, then lighter, then heavier; below 400 lighter first; above 500 heavier first.
// Faces of the asked style (upright unless italic) are preferred. Returns an index into faces.
[[nodiscard]] constexpr std::optional<std::size_t> pick(std::span<const Face> faces, std::string_view family,
                                                        std::int32_t weight, bool italic = false) {
  const auto wanted = lowercase(family);
  std::vector<std::size_t> in_family;
  for (std::size_t i = 0; i < faces.size(); ++i)
    if (std::ranges::find(faces[i].families, wanted) != faces[i].families.end()) in_family.push_back(i);
  if (std::ranges::any_of(in_family, [&](std::size_t i) { return faces[i].italic == italic; }))
    std::erase_if(in_family, [&](std::size_t i) { return faces[i].italic != italic; });
  if (in_family.empty()) return std::nullopt;

  // Lower rank is better: (group, distance) where group orders the search directions.
  const auto rank = [&](std::size_t i) {
    const std::int32_t w = faces[i].weight;
    if (w == weight) return std::pair{0, 0};
    const bool heavier = w > weight;
    if (weight >= 400 && weight <= 500) {
      if (heavier && w <= 500) return std::pair{1, w - weight};
      if (!heavier) return std::pair{2, weight - w};
      return std::pair{3, w - weight};
    }
    if (weight < 400) return heavier ? std::pair{2, w - weight} : std::pair{1, weight - w};
    return heavier ? std::pair{1, w - weight} : std::pair{2, weight - w};
  };
  return *std::ranges::min_element(in_family, {}, rank);
}

}  // namespace nbar::text
