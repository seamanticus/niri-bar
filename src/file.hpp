#pragma once

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "fd.hpp"

namespace nbar {

// The whole file, read until end-of-file; nullopt when it cannot be opened or a read fails.
// The size stat reports is only a hint: sysfs files report 4096 and procfs files 0
// whatever they hold. Files past 256 MiB are refused rather than read.
[[nodiscard]] inline std::optional<std::vector<std::uint8_t>> read_file(const char* path) {
  constexpr std::size_t max_size = std::size_t{256} << 20;
  const Fd fd{::open(path, O_RDONLY | O_CLOEXEC)};
  if (!fd) return std::nullopt;
  std::vector<std::uint8_t> data;
  struct stat st{};
  if (::fstat(fd.get(), &st) == 0 && st.st_size > 0 && static_cast<std::size_t>(st.st_size) <= max_size)
    data.reserve(static_cast<std::size_t>(st.st_size));
  std::array<std::uint8_t, 16384> buf{};
  for (;;) {
    const auto n = ::read(fd.get(), buf.data(), buf.size());
    if (n < 0 && errno == EINTR) continue;
    if (n < 0) return std::nullopt;
    if (n == 0) return data;
    if (data.size() + static_cast<std::size_t>(n) > max_size) return std::nullopt;
    data.insert(data.end(), buf.begin(), buf.begin() + n);
  }
}

// The file as text; nullopt as read_file.
[[nodiscard]] inline std::optional<std::string> read_text(const std::string& path) {
  auto b = read_file(path.c_str());
  if (!b) return std::nullopt;
  return std::string{b->begin(), b->end()};
}

}  // namespace nbar
