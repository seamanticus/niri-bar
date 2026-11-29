#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "wl/protocol.hpp"

// Wayland wire format: an 8-byte header (object id, then size << 16 | opcode), then 32-bit
// aligned arguments in host byte order. File descriptors travel out of band (SCM_RIGHTS).
namespace nbar::wl {

static_assert(std::endian::native == std::endian::little, "the encoders below write host order as little-endian");

using Bytes = std::span<const std::uint8_t>;

inline constexpr std::size_t header_size = 8;
inline constexpr std::size_t max_message = 4096;  // libwayland's limit for one message

// Requests ready to send: the bytes and, in order, the fds they carry. The fds are borrowed;
// whoever owns them keeps them open until the send.
struct Outbox {
  std::vector<std::uint8_t> bytes;
  std::vector<int> fds;
};

// Builds one request. Each argument must match the next letter of the message's signature;
// a mismatch is a bug in this program, so it terminates (and fails a constant evaluation).
class Request {
 public:
  constexpr Request(std::uint32_t object, const Message& m) : m_{m}, object_{object} {
    if (m.dir != Dir::request || object == 0) std::terminate();
  }

  constexpr Request& u32(std::uint32_t v) {
    take('u', false);
    return put(v);
  }
  constexpr Request& i32(std::int32_t v) {
    take('i', false);
    return put(std::bit_cast<std::uint32_t>(v));
  }
  constexpr Request& object(std::uint32_t id) {  // 0 is null, allowed only where the protocol says so
    take('o', id == 0);
    return put(id);
  }
  constexpr Request& new_id(std::uint32_t id) {
    take('n', id == 0);
    return put(id);
  }
  constexpr Request& string(std::string_view s) {
    take('s', false);
    put(static_cast<std::uint32_t>(s.size() + 1));
    for (const char c : s) args_.push_back(static_cast<std::uint8_t>(c));
    args_.push_back(0);
    while (args_.size() % 4) args_.push_back(0);
    return *this;
  }
  constexpr Request& fd(int fd) {
    take('h', fd < 0);
    fds_.push_back(fd);
    return *this;
  }

  // Appends the finished message; every signature letter must have been written.
  constexpr void into(Outbox& out) const {
    if (at_ != m_.signature.size() || header_size + args_.size() > max_message) std::terminate();
    put_le(out.bytes, object_);
    put_le(out.bytes, static_cast<std::uint32_t>((header_size + args_.size()) << 16 | m_.opcode));
    out.bytes.insert(out.bytes.end(), args_.begin(), args_.end());
    out.fds.insert(out.fds.end(), fds_.begin(), fds_.end());
  }

 private:
  static constexpr void put_le(std::vector<std::uint8_t>& b, std::uint32_t v) {
    for (int s = 0; s < 32; s += 8) b.push_back(static_cast<std::uint8_t>(v >> s));
  }
  constexpr Request& put(std::uint32_t v) {
    put_le(args_, v);
    return *this;
  }
  constexpr void take(char letter, bool null) {
    const bool nullable = at_ < m_.signature.size() && m_.signature[at_] == '?';
    if (nullable) ++at_;
    if (at_ >= m_.signature.size() || m_.signature[at_] != letter || (null && !nullable)) std::terminate();
    ++at_;
  }

  Message m_;
  std::uint32_t object_;
  std::size_t at_ = 0;
  std::vector<std::uint8_t> args_;
  std::vector<int> fds_;
};

struct Event {
  std::uint32_t object;
  std::uint16_t opcode;
  Bytes args;
};

[[nodiscard]] constexpr std::optional<std::uint32_t> le32(Bytes b, std::size_t at) {
  if (at > b.size() || b.size() - at < 4) return std::nullopt;
  return std::uint32_t{b[at]} | std::uint32_t{b[at + 1]} << 8 | std::uint32_t{b[at + 2]} << 16 |
         std::uint32_t{b[at + 3]} << 24;
}

// The next whole event at the front of b and its total size, nullopt until one is complete.
// A size below the header or not 32-bit aligned is malformed: reported as size 0.
[[nodiscard]] constexpr std::optional<std::pair<Event, std::size_t>> next_event(Bytes b) {
  const auto object = le32(b, 0);
  const auto word = le32(b, 4);
  if (!object || !word) return std::nullopt;
  const std::size_t size = *word >> 16;
  if (size < header_size || size % 4) return std::pair{Event{}, std::size_t{0}};
  if (b.size() < size) return std::nullopt;
  return std::pair{Event{*object, static_cast<std::uint16_t>(*word & 0xFFFF), b.subspan(header_size, size - header_size)},
                   size};
}

// Reads an event's arguments in signature order. Asking for the wrong letter terminates (a
// bug); malformed bytes give nullopt, and done() is false if bytes are left over.
class Args {
 public:
  constexpr Args(const Message& m, Bytes b) : m_{m}, b_{b} {
    if (m.dir != Dir::event) std::terminate();
  }

  [[nodiscard]] constexpr std::optional<std::uint32_t> u32() { return word('u'); }
  [[nodiscard]] constexpr std::optional<std::uint32_t> object() { return word('o'); }
  [[nodiscard]] constexpr std::optional<std::int32_t> i32() {
    return word('i').transform([](std::uint32_t v) { return std::bit_cast<std::int32_t>(v); });
  }
  // wl_fixed: signed 24.8 fixed point, returned raw (value * 256).
  [[nodiscard]] constexpr std::optional<std::int32_t> fixed() {
    return word('f').transform([](std::uint32_t v) { return std::bit_cast<std::int32_t>(v); });
  }
  [[nodiscard]] constexpr std::optional<std::string> string() {
    take('s');
    const auto length = le32(b_, at_);
    if (!length || *length == 0) return std::nullopt;  // null: none of the strings we read may be null
    const std::size_t padded = (std::size_t{*length} + 3) / 4 * 4;
    if (b_.size() - at_ - 4 < padded || b_[at_ + 4 + *length - 1] != 0) return std::nullopt;
    std::string s(b_.begin() + static_cast<std::ptrdiff_t>(at_ + 4),
                  b_.begin() + static_cast<std::ptrdiff_t>(at_ + 4 + *length - 1));
    at_ += 4 + padded;
    return s;
  }
  [[nodiscard]] constexpr bool done() const { return sig_ == m_.signature.size() && at_ == b_.size(); }

 private:
  constexpr void take(char letter) {
    if (sig_ < m_.signature.size() && m_.signature[sig_] == '?') ++sig_;
    if (sig_ >= m_.signature.size() || m_.signature[sig_] != letter) std::terminate();
    ++sig_;
  }
  constexpr std::optional<std::uint32_t> word(char letter) {
    take(letter);
    const auto v = le32(b_, at_);
    if (v) at_ += 4;
    return v;
  }

  Message m_;
  Bytes b_;
  std::size_t sig_ = 0, at_ = 0;
};

}  // namespace nbar::wl
