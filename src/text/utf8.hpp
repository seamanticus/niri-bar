#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace nbar::text {

inline constexpr char32_t replacement = U'\uFFFD';

// Malformed input (overlong forms, surrogates, past U+10FFFF, truncated sequences) becomes
// one U+FFFD per offending byte, so script output never stops a line from drawing.
[[nodiscard]] constexpr std::vector<char32_t> decode_utf8(std::string_view s) {
  std::vector<char32_t> out;
  out.reserve(s.size());
  std::size_t i = 0;
  while (i < s.size()) {
    const auto b0 = static_cast<std::uint8_t>(s[i]);
    const std::size_t len = b0 < 0x80 ? 1 : (b0 >> 5) == 0x6 ? 2 : (b0 >> 4) == 0xE ? 3 : (b0 >> 3) == 0x1E ? 4 : 0;
    if (len == 1) {
      out.push_back(b0);
      ++i;
      continue;
    }
    char32_t c = len == 2 ? b0 & 0x1Fu : len == 3 ? b0 & 0x0Fu : b0 & 0x07u;
    bool ok = len != 0 && i + len <= s.size();
    for (std::size_t k = 1; ok && k < len; ++k) {
      const auto b = static_cast<std::uint8_t>(s[i + k]);
      ok = (b & 0xC0) == 0x80;
      c = c << 6 | (b & 0x3Fu);
    }
    constexpr char32_t least[] = {0, 0, 0x80, 0x800, 0x10000};
    ok = ok && c >= least[len] && c <= 0x10FFFF && !(c >= 0xD800 && c <= 0xDFFF);
    out.push_back(ok ? c : replacement);
    i += ok ? len : 1;
  }
  return out;
}

}  // namespace nbar::text
