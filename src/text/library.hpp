#pragma once

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "fd.hpp"
#include "mapping.hpp"
#include "text/face.hpp"
#include "text/font.hpp"
#include "text/raster.hpp"
#include "text/utf8.hpp"

// Finds fonts on disk and keeps the ones in use mapped, with their rasterised glyphs.
namespace nbar::text {

// $XDG_DATA_HOME/fonts (default ~/.local/share/fonts), then each $XDG_DATA_DIRS entry's
// fonts (default /usr/local/share:/usr/share), as the XDG base directory spec orders them.
[[nodiscard]] inline std::vector<std::string> font_dirs() {
  std::vector<std::string> dirs;
  const char* home = std::getenv("HOME");
  if (const char* d = std::getenv("XDG_DATA_HOME"); d && *d) dirs.push_back(std::string{d} + "/fonts");
  else if (home) dirs.push_back(std::string{home} + "/.local/share/fonts");
  const char* list = std::getenv("XDG_DATA_DIRS");
  std::string_view rest = list && *list ? list : "/usr/local/share:/usr/share";
  while (!rest.empty()) {
    const auto colon = rest.find(':');
    if (const auto d = rest.substr(0, colon); !d.empty()) dirs.push_back(std::string{d} + "/fonts");
    rest = colon == rest.npos ? std::string_view{} : rest.substr(colon + 1);
  }
  return dirs;
}

struct FaceFile {
  std::string path;
  Face face;
};

// Every TrueType file under dirs, read only as far as describe() needs. Symlinked
// directories are not followed, which also rules out loops.
[[nodiscard]] inline std::vector<FaceFile> scan(const std::vector<std::string>& dirs) {
  std::vector<FaceFile> out;
  const auto visit = [&](auto& self, const std::string& dir, int depth) -> void {
    if (depth > 8) return;
    struct Close {
      void operator()(DIR* d) const { ::closedir(d); }
    };
    const std::unique_ptr<DIR, Close> d{::opendir(dir.c_str())};
    if (!d) return;
    while (const dirent* e = ::readdir(d.get())) {
      const std::string_view name = e->d_name;
      if (name.starts_with('.')) continue;
      const std::string path = dir + "/" + std::string{name};
      if (e->d_type == DT_DIR) {
        self(self, path, depth + 1);
        continue;
      }
      if (!(name.ends_with(".ttf") || name.ends_with(".TTF"))) continue;
      const Fd fd{::open(path.c_str(), O_RDONLY | O_CLOEXEC)};
      if (!fd) continue;
      const auto fetch = [&](std::size_t offset, std::size_t length) -> std::optional<std::vector<std::uint8_t>> {
        std::vector<std::uint8_t> b(length);
        if (::pread(fd.get(), b.data(), length, static_cast<off_t>(offset)) != static_cast<ssize_t>(length))
          return std::nullopt;
        return b;
      };
      if (auto face = describe(fetch)) out.push_back({path, std::move(*face)});
    }
  };
  for (const auto& dir : dirs) visit(visit, dir, 0);
  return out;
}

struct Placed {
  std::uint16_t glyph;
  std::int32_t x;  // pixels from the start of the run
};

struct Run {
  std::vector<Placed> glyphs;
  std::int32_t width = 0;
};

// One mapped font file and the glyphs rasterised from it so far.
class Typeface {
 public:
  [[nodiscard]] static std::optional<Typeface> open(const std::string& path) {
    Fd fd{::open(path.c_str(), O_RDONLY | O_CLOEXEC)};
    struct stat st{};
    if (!fd || ::fstat(fd.get(), &st) != 0 || st.st_size <= 0) return std::nullopt;
    Mapping map{fd.get(), static_cast<std::size_t>(st.st_size), false};
    if (!map) return std::nullopt;
    // The Font views the mapping, whose address does not change when the Mapping moves.
    const auto font = Font::parse(map.bytes());
    if (!font) return std::nullopt;
    return Typeface{std::move(map), *font};
  }

  [[nodiscard]] const Font& font() const { return font_; }

  [[nodiscard]] std::int32_t scaled(std::int64_t units, std::int32_t px) const {
    const std::int64_t upem = font_.units_per_em();
    const std::int64_t v = units * px;
    return static_cast<std::int32_t>(v >= 0 ? (v + upem / 2) / upem : -((-v + upem / 2) / upem));
  }
  [[nodiscard]] std::int32_t ascent(std::int32_t px) const { return scaled(font_.ascender(), px); }
  [[nodiscard]] std::int32_t descent(std::int32_t px) const { return -scaled(font_.descender(), px); }

  // Glyph positions for text at px; advances add up in font units so rounding never drifts.
  [[nodiscard]] Run shape(std::string_view utf8, std::int32_t px) const {
    Run run;
    std::int64_t pen = 0;
    for (const char32_t c : decode_utf8(utf8)) {
      const auto g = font_.glyph(c);
      run.glyphs.push_back({g, scaled(pen, px)});
      pen += font_.advance(g);
    }
    run.width = scaled(pen, px);
    return run;
  }

  // Cached; a glyph whose outline is malformed draws as nothing.
  [[nodiscard]] const Bitmap& glyph(std::uint16_t id, std::int32_t px) {
    const auto key = std::pair{id, px};
    if (const auto it = cache_.find(key); it != cache_.end()) return it->second;
    Bitmap b = font_.outline(id).transform([&](const Outline& o) { return rasterize(o, px, font_.units_per_em()); })
                   .value_or(Bitmap{0, 0, 0, 0, {}});
    return cache_.emplace(key, std::move(b)).first->second;
  }

  // Drops cached glyphs, e.g. after the output scale changed.
  void forget_glyphs() { cache_.clear(); }

 private:
  Typeface(Mapping map, Font font) : map_{std::move(map)}, font_{font} {}

  Mapping map_;
  Font font_;
  std::map<std::pair<std::uint16_t, std::int32_t>, Bitmap> cache_;
};

// Families resolved to files on first use and kept open.
class Library {
 public:
  explicit Library(std::vector<FaceFile> files) : files_{std::move(files)} {
    for (const auto& f : files_) faces_.push_back(f.face);
  }

  // The first family in the list that has a face, at the nearest weight; nullptr if none does.
  [[nodiscard]] Typeface* get(const std::vector<std::string>& families, std::int32_t weight, bool italic = false) {
    for (const auto& family : families) {
      const auto i = pick(faces_, family, weight, italic);
      if (!i) continue;
      if (const auto it = open_.find(*i); it != open_.end()) return it->second ? &*it->second : nullptr;
      auto t = Typeface::open(files_[*i].path);
      auto& slot = open_[*i];
      slot = std::move(t);
      if (slot) return &*slot;
    }
    return nullptr;
  }

  [[nodiscard]] const std::vector<FaceFile>& files() const { return files_; }

  void forget_glyphs() {
    for (auto& [_, t] : open_)
      if (t) t->forget_glyphs();
  }

 private:
  std::vector<FaceFile> files_;
  std::vector<Face> faces_;
  std::map<std::size_t, std::optional<Typeface>> open_;  // by index into files_; nullopt: failed to open
};

}  // namespace nbar::text
