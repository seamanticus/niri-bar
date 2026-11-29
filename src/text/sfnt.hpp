#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

// Bounds-checked big-endian reads over an sfnt (TrueType) file.
namespace nbar::text {

using Bytes = std::span<const std::uint8_t>;

[[nodiscard]] constexpr bool fits(Bytes b, std::size_t at, std::size_t n) {
  return at <= b.size() && b.size() - at >= n;
}

[[nodiscard]] constexpr std::optional<std::uint8_t> u8(Bytes b, std::size_t at) {
  if (!fits(b, at, 1)) return std::nullopt;
  return b[at];
}

[[nodiscard]] constexpr std::optional<std::int8_t> i8(Bytes b, std::size_t at) {
  return u8(b, at).transform([](std::uint8_t v) { return std::bit_cast<std::int8_t>(v); });
}

[[nodiscard]] constexpr std::optional<std::uint16_t> u16(Bytes b, std::size_t at) {
  if (!fits(b, at, 2)) return std::nullopt;
  return static_cast<std::uint16_t>(b[at] << 8 | b[at + 1]);
}

[[nodiscard]] constexpr std::optional<std::int16_t> i16(Bytes b, std::size_t at) {
  return u16(b, at).transform([](std::uint16_t v) { return std::bit_cast<std::int16_t>(v); });
}

[[nodiscard]] constexpr std::optional<std::uint32_t> u32(Bytes b, std::size_t at) {
  if (!fits(b, at, 4)) return std::nullopt;
  return std::uint32_t{b[at]} << 24 | std::uint32_t{b[at + 1]} << 16 | std::uint32_t{b[at + 2]} << 8 |
         std::uint32_t{b[at + 3]};
}

[[nodiscard]] constexpr std::optional<Bytes> slice(Bytes b, std::size_t at, std::size_t n) {
  if (!fits(b, at, n)) return std::nullopt;
  return b.subspan(at, n);
}

[[nodiscard]] consteval std::uint32_t tag(const char (&s)[5]) {
  return std::uint32_t{static_cast<std::uint8_t>(s[0])} << 24 | std::uint32_t{static_cast<std::uint8_t>(s[1])} << 16 |
         std::uint32_t{static_cast<std::uint8_t>(s[2])} << 8 | std::uint32_t{static_cast<std::uint8_t>(s[3])};
}

// The table directory: numTables at 4, then 16-byte records {tag, checksum, offset, length} from 12.
[[nodiscard]] constexpr std::optional<Bytes> table(Bytes font, std::uint32_t wanted) {
  const auto count = u16(font, 4);
  if (!count) return std::nullopt;
  for (std::size_t i = 0; i < *count; ++i) {
    const std::size_t rec = 12 + 16 * i;
    const auto t = u32(font, rec);
    const auto offset = u32(font, rec + 8);
    const auto length = u32(font, rec + 12);
    if (!t || !offset || !length) return std::nullopt;
    if (*t == wanted) return slice(font, *offset, *length);
  }
  return std::nullopt;
}

}  // namespace nbar::text
