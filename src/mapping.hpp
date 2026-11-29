#pragma once

#include <sys/mman.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace nbar {

// Owns one shared mapping; empty when mmap failed or after a move.
class Mapping {
 public:
  Mapping() = default;
  // Read-only mappings are private: font files are read, never written.
  Mapping(int fd, std::size_t size, bool writable = true) {
    void* p = ::mmap(nullptr, size, writable ? PROT_READ | PROT_WRITE : PROT_READ, writable ? MAP_SHARED : MAP_PRIVATE,
                     fd, 0);
    if (p != MAP_FAILED) data_ = static_cast<std::uint8_t*>(p), size_ = size;
  }
  Mapping(Mapping&& o) noexcept : data_{std::exchange(o.data_, nullptr)}, size_{std::exchange(o.size_, 0)} {}
  Mapping& operator=(Mapping&& o) noexcept {
    if (this != &o) {
      reset();
      data_ = std::exchange(o.data_, nullptr);
      size_ = std::exchange(o.size_, 0);
    }
    return *this;
  }
  ~Mapping() { reset(); }

  [[nodiscard]] std::span<std::uint8_t> bytes() const { return {data_, size_}; }
  [[nodiscard]] explicit operator bool() const { return data_ != nullptr; }

 private:
  void reset() {
    if (data_) ::munmap(data_, size_);
    data_ = nullptr, size_ = 0;
  }

  std::uint8_t* data_ = nullptr;
  std::size_t size_ = 0;
};

}  // namespace nbar
