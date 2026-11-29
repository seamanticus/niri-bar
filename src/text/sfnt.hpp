#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "bytes.hpp"

// The sfnt (TrueType) table directory.
namespace nbar::text {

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
