#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// Bounds-checked big-endian reads and writes, shared by every binary format the bar speaks.
namespace nbar {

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

constexpr void put_u32(std::vector<std::uint8_t>& out, std::uint32_t v) {
  for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<std::uint8_t>(v >> shift));
}

}  // namespace nbar
