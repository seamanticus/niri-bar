#pragma once

#include <unistd.h>

#include <cerrno>
#include <format>
#include <string>
#include <utility>

namespace nbar {

// std::println(stderr, ...) that cannot fail: std::print throws when stderr is a closed pipe,
// which would end the bar; a diagnostic that cannot be written is dropped instead.
template <class... Args>
void eprintln(std::format_string<Args...> fmt, Args&&... args) {
  std::string line = std::format(fmt, std::forward<Args>(args)...);
  line.push_back('\n');
  std::size_t at = 0;
  while (at < line.size()) {
    const auto n = ::write(STDERR_FILENO, line.data() + at, line.size() - at);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return;
    at += static_cast<std::size_t>(n);
  }
}

}  // namespace nbar
