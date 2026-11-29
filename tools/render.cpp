// Renders one line of text to a binary PGM on stdout, to eyeball the rasteriser:
//   niri-bar-render FONT.ttf PX 'TEXT' > out.pgm

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <print>
#include <string_view>
#include <vector>

#include "text/font.hpp"
#include "text/raster.hpp"
#include "text/utf8.hpp"

namespace {

std::optional<std::vector<std::uint8_t>> read_file(const char* path) {
  const int fd = ::open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return std::nullopt;
  std::vector<std::uint8_t> data;
  struct stat st{};
  if (::fstat(fd, &st) == 0 && st.st_size > 0) data.resize(static_cast<std::size_t>(st.st_size));
  std::size_t got = 0;
  while (got < data.size()) {
    const auto n = ::read(fd, data.data() + got, data.size() - got);
    if (n <= 0) break;
    got += static_cast<std::size_t>(n);
  }
  ::close(fd);
  if (got != data.size() || data.empty()) return std::nullopt;
  return data;
}

}  // namespace

int main(int argc, char** argv) {
  using namespace nbar::text;
  if (argc != 4) {
    std::println(stderr, "usage: {} FONT PX TEXT > out.pgm", argc > 0 ? argv[0] : "niri-bar-render");
    return 2;
  }
  const std::string_view px_arg{argv[2]};
  std::int32_t px = 0;
  if (std::from_chars(px_arg.data(), px_arg.data() + px_arg.size(), px).ec != std::errc{} || px <= 0 || px > 512) {
    std::println(stderr, "PX must be 1..512, got '{}'", px_arg);
    return 2;
  }
  const auto data = read_file(argv[1]);
  if (!data) {
    std::println(stderr, "cannot read {}", argv[1]);
    return 1;
  }
  const auto font = Font::parse(*data);
  if (!font) {
    std::println(stderr, "{} is not a TrueType (glyf) font", argv[1]);
    return 1;
  }

  const std::int64_t upem = font->units_per_em();
  const auto scaled = [&](std::int64_t units) { return static_cast<std::int32_t>((units * px + upem / 2) / upem); };
  const std::int32_t ascent = scaled(font->ascender()), height = ascent - scaled(font->descender());

  struct Placed {
    Bitmap bitmap;
    std::int32_t x;
  };
  std::vector<Placed> placed;
  std::int64_t pen = 0;  // font units; rounding per glyph keeps advances from drifting
  for (const char32_t c : decode_utf8(argv[3])) {
    const auto g = font->glyph(c);
    if (const auto o = font->outline(g)) placed.push_back({rasterize(*o, px, font->units_per_em()), scaled(pen)});
    pen += font->advance(g);
  }

  // A glyph's ink can overhang its advance; the last one would be clipped otherwise.
  std::int32_t width = std::max(1, scaled(pen));
  for (const auto& [b, x0] : placed) width = std::max(width, x0 + b.left + b.width);
  std::vector<std::uint8_t> image(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), 0);
  for (const auto& [b, x0] : placed) {
    for (std::int32_t row = 0; row < b.height; ++row) {
      for (std::int32_t col = 0; col < b.width; ++col) {
        const std::int32_t x = x0 + b.left + col, y = ascent - b.top + row;
        if (x < 0 || x >= width || y < 0 || y >= height) continue;
        auto& dst = image[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)];
        const int sum = dst + b.alpha[static_cast<std::size_t>(row) * static_cast<std::size_t>(b.width) +
                                      static_cast<std::size_t>(col)];
        dst = static_cast<std::uint8_t>(std::min(sum, 255));
      }
    }
  }
  std::print("P5\n{} {}\n255\n", width, height);
  std::fflush(stdout);
  return std::fwrite(image.data(), 1, image.size(), stdout) == image.size() ? 0 : 1;
}
