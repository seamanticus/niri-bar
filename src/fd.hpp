#pragma once

#include <unistd.h>

#include <utility>

namespace nbar {

// Owns one file descriptor; -1 means none.
class Fd {
 public:
  constexpr Fd() = default;
  constexpr explicit Fd(int fd) : fd_{fd} {}
  Fd(Fd&& o) noexcept : fd_{std::exchange(o.fd_, -1)} {}
  Fd& operator=(Fd&& o) noexcept {
    if (this != &o) {
      reset();
      fd_ = std::exchange(o.fd_, -1);
    }
    return *this;
  }
  ~Fd() { reset(); }

  [[nodiscard]] constexpr int get() const { return fd_; }
  [[nodiscard]] constexpr explicit operator bool() const { return fd_ >= 0; }

 private:
  void reset() {
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
  }

  int fd_ = -1;
};

}  // namespace nbar
