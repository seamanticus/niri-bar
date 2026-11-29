#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bytes.hpp"

// The PulseAudio native protocol framing and its tagged values ("tagstruct"), as served by
// pipewire-pulse. Layouts follow pipewire's module-protocol-pulse/message.c.
namespace nbar::pulse {

// PA_COMMAND_* numbers.
namespace command {
inline constexpr std::uint32_t error = 0, reply = 2, auth = 8, set_client_name = 9, get_sink_info = 21,
                               get_source_info = 23, subscribe = 35, set_sink_volume = 36, set_source_volume = 38,
                               set_sink_mute = 39, set_source_mute = 40, subscribe_event = 66;
}

namespace tag {
inline constexpr std::uint8_t string = 't', string_null = 'N', u32 = 'L', u8 = 'B', usec = 'U', sample_spec = 'a',
                              arbitrary = 'x', boolean_true = '1', boolean_false = '0', channel_map = 'm',
                              cvolume = 'v', proplist = 'P', volume = 'V';
}

inline constexpr std::uint32_t control_channel = 0xFFFFFFFF;  // command packets; others carry audio
inline constexpr std::uint32_t no_index = 0xFFFFFFFF;
inline constexpr std::size_t descriptor_size = 20;  // length, channel, offset hi/lo, flags
inline constexpr std::size_t max_frame = 16 * 1024 * 1024;
inline constexpr std::size_t cookie_size = 256;
inline constexpr std::size_t max_channels = 32;

// One command packet: the command number and request tag, then the arguments.
class Writer {
 public:
  constexpr Writer(std::uint32_t cmd, std::uint32_t request) { u32(cmd).u32(request); }

  constexpr Writer& u32(std::uint32_t v) {
    body_.push_back(tag::u32);
    put_u32(body_, v);
    return *this;
  }
  constexpr Writer& boolean(bool v) {
    body_.push_back(v ? tag::boolean_true : tag::boolean_false);
    return *this;
  }
  constexpr Writer& string(std::string_view s) {
    body_.push_back(tag::string);
    for (const char c : s) body_.push_back(static_cast<std::uint8_t>(c));
    body_.push_back(0);
    return *this;
  }
  constexpr Writer& null_string() {
    body_.push_back(tag::string_null);
    return *this;
  }
  constexpr Writer& arbitrary(Bytes b) {
    body_.push_back(tag::arbitrary);
    put_u32(body_, static_cast<std::uint32_t>(b.size()));
    body_.insert(body_.end(), b.begin(), b.end());
    return *this;
  }
  // At most max_channels values; the caller's volumes come from the server, which sends no more.
  constexpr Writer& cvolume(std::span<const std::uint32_t> v) {
    body_.push_back(tag::cvolume);
    body_.push_back(static_cast<std::uint8_t>(v.size()));
    for (const auto x : v) put_u32(body_, x);
    return *this;
  }
  // Each value is sent NUL-terminated, as libpulse does for string properties.
  constexpr Writer& proplist(std::span<const std::pair<std::string_view, std::string_view>> props) {
    body_.push_back(tag::proplist);
    for (const auto& [key, value] : props) {
      string(key);
      std::vector<std::uint8_t> v(value.begin(), value.end());
      v.push_back(0);
      u32(static_cast<std::uint32_t>(v.size()));
      arbitrary(v);
    }
    return null_string();
  }

  [[nodiscard]] constexpr std::vector<std::uint8_t> frame() const {
    std::vector<std::uint8_t> out;
    out.reserve(descriptor_size + body_.size());
    put_u32(out, static_cast<std::uint32_t>(body_.size()));
    put_u32(out, control_channel);
    for (int i = 0; i < 3; ++i) put_u32(out, 0);
    out.insert(out.end(), body_.begin(), body_.end());
    return out;
  }

 private:
  std::vector<std::uint8_t> body_;
};

// Reads tagged values in order; each read checks its tag and the remaining length.
class Reader {
 public:
  constexpr explicit Reader(Bytes b) : b_{b} {}

  [[nodiscard]] constexpr std::optional<std::uint32_t> u32() {
    if (!expect(tag::u32)) return std::nullopt;
    return raw32();
  }
  [[nodiscard]] constexpr std::optional<std::uint8_t> u8() {
    if (!expect(tag::u8)) return std::nullopt;
    return raw8();
  }
  [[nodiscard]] constexpr std::optional<bool> boolean() {
    const auto t = raw8();
    if (t == tag::boolean_true) return true;
    if (t == tag::boolean_false) return false;
    return std::nullopt;
  }
  // A null string reads as empty: nothing this bar shows tells the two apart.
  [[nodiscard]] constexpr std::optional<std::string> string() {
    const auto t = raw8();
    if (t == tag::string_null) return std::string{};
    if (t != tag::string) return std::nullopt;
    std::string s;
    for (;;) {
      const auto c = raw8();
      if (!c) return std::nullopt;
      if (*c == 0) return s;
      s.push_back(static_cast<char>(*c));
    }
  }
  [[nodiscard]] constexpr bool usec() { return expect(tag::usec) && skip(8); }
  [[nodiscard]] constexpr bool sample_spec() { return expect(tag::sample_spec) && skip(6); }
  [[nodiscard]] constexpr bool volume() { return expect(tag::volume) && skip(4); }
  [[nodiscard]] constexpr bool channel_map() {
    if (!expect(tag::channel_map)) return false;
    const auto n = raw8();
    return n && skip(*n);
  }
  [[nodiscard]] constexpr std::optional<std::vector<std::uint32_t>> cvolume() {
    if (!expect(tag::cvolume)) return std::nullopt;
    const auto n = raw8();
    if (!n || *n == 0 || *n > max_channels) return std::nullopt;
    std::vector<std::uint32_t> v;
    for (std::size_t i = 0; i < *n; ++i) {
      const auto x = raw32();
      if (!x) return std::nullopt;
      v.push_back(*x);
    }
    return v;
  }
  // Keys with their values; one trailing NUL is dropped from each value.
  [[nodiscard]] constexpr std::optional<std::vector<std::pair<std::string, std::string>>> proplist() {
    if (!expect(tag::proplist)) return std::nullopt;
    std::vector<std::pair<std::string, std::string>> props;
    for (;;) {
      if (nbar::u8(b_, at_) == tag::string_null) {
        ++at_;
        return props;
      }
      auto key = string();
      const auto length = u32();
      if (!key || !length || !expect(tag::arbitrary) || raw32() != *length) return std::nullopt;
      const auto value = slice(b_, at_, *length);
      if (!value) return std::nullopt;
      at_ += *length;
      std::string v(value->begin(), value->end() - (!value->empty() && value->back() == 0));
      props.emplace_back(std::move(*key), std::move(v));
    }
  }

 private:
  [[nodiscard]] constexpr std::optional<std::uint8_t> raw8() {
    const auto v = nbar::u8(b_, at_);
    if (v) ++at_;
    return v;
  }
  [[nodiscard]] constexpr std::optional<std::uint32_t> raw32() {
    const auto v = nbar::u32(b_, at_);
    if (v) at_ += 4;
    return v;
  }
  [[nodiscard]] constexpr bool expect(std::uint8_t t) { return raw8() == t; }
  [[nodiscard]] constexpr bool skip(std::size_t n) {
    if (!fits(b_, at_, n)) return false;
    at_ += n;
    return true;
  }

  Bytes b_;
  std::size_t at_ = 0;
};

}  // namespace nbar::pulse
