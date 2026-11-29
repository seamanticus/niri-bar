#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "config/json.hpp"

// Waybar's format strings, which are fmt's: literal text, {{ and }}, and replacement fields
// {name:spec}. The spec subset is [[fill]align][0][width][.precision][f], plus a strftime spec
// ({:%H:%M}) for the clock. Numbers are exact decimals, so formatting is deterministic.
namespace nbar::format {

enum class Align : std::uint8_t { none, left, right, center };

struct Spec {
  char32_t fill = U' ';
  Align align = Align::none;
  bool zero = false;
  std::size_t width = 0;
  std::optional<std::int32_t> precision;
  friend constexpr bool operator==(const Spec&, const Spec&) = default;
};

struct Field {
  std::string name;  // empty: {} or {:...}
  Spec spec;
  std::optional<std::string> time;  // a strftime spec: {:%H:%M}
  friend constexpr bool operator==(const Field&, const Field&) = default;
};

using Piece = std::variant<std::string, Field>;

using Arg = std::variant<std::string, json::Number>;

[[nodiscard]] constexpr std::size_t code_points(std::string_view s) {
  std::size_t n = 0;
  for (const char c : s) n += (static_cast<unsigned char>(c) & 0xC0) != 0x80;
  return n;
}

constexpr void put_utf8(std::string& out, char32_t c) {
  const auto b = [&](std::uint32_t x) { out.push_back(static_cast<char>(x)); };
  if (c < 0x80) b(c);
  else if (c < 0x800) b(0xC0 | c >> 6), b(0x80 | (c & 0x3F));
  else if (c < 0x10000) b(0xE0 | c >> 12), b(0x80 | (c >> 6 & 0x3F)), b(0x80 | (c & 0x3F));
  else b(0xF0 | c >> 18), b(0x80 | (c >> 12 & 0x3F)), b(0x80 | (c >> 6 & 0x3F)), b(0x80 | (c & 0x3F));
}

// Fixed-point text of n with `places` decimals, rounded half away from zero.
[[nodiscard]] constexpr std::string fixed(json::Number n, std::int32_t places) {
  const auto scaled = n.scaled(places);
  if (!scaled) return "?";
  const std::int64_t v = *scaled;
  std::string digits;
  std::uint64_t u = v < 0 ? std::uint64_t(-(v + 1)) + 1 : std::uint64_t(v);  // |v| without overflow
  do digits.insert(digits.begin(), static_cast<char>('0' + u % 10)); while (u /= 10);
  if (places > 0) {
    while (digits.size() <= static_cast<std::size_t>(places)) digits.insert(digits.begin(), '0');
    digits.insert(digits.end() - places, '.');
  }
  return v < 0 ? "-" + digits : digits;
}

// Shortest exact text of n: an integer when it is one, else its decimal digits.
[[nodiscard]] constexpr std::string plain(json::Number n) {
  return fixed(n, n.exponent() < 0 ? -n.exponent() : 0);
}

class Template {
 public:
  [[nodiscard]] static constexpr std::expected<Template, std::string> parse(std::string_view s) {
    Template t;
    std::string text;
    for (std::size_t i = 0; i < s.size(); ++i) {
      const char c = s[i];
      if (c == '}') {
        if (i + 1 < s.size() && s[i + 1] == '}') {
          text.push_back('}');
          ++i;
          continue;
        }
        return std::unexpected{"unmatched '}' in format \"" + std::string{s} + "\""};
      }
      if (c != '{') {
        text.push_back(c);
        continue;
      }
      if (i + 1 < s.size() && s[i + 1] == '{') {
        text.push_back('{');
        ++i;
        continue;
      }
      const auto close = s.find('}', i);
      if (close == s.npos) return std::unexpected{"unclosed '{' in format \"" + std::string{s} + "\""};
      auto field = parse_field(s.substr(i + 1, close - i - 1));
      if (!field) return std::unexpected{field.error() + " in format \"" + std::string{s} + "\""};
      if (!text.empty()) t.pieces_.push_back(std::exchange(text, {}));
      t.pieces_.push_back(std::move(*field));
      i = close;
    }
    if (!text.empty()) t.pieces_.push_back(std::move(text));
    return t;
  }

  [[nodiscard]] constexpr const std::vector<Piece>& pieces() const { return pieces_; }

  // Every field name; "" for {} and {:...}.
  [[nodiscard]] constexpr std::vector<std::string> names() const {
    std::vector<std::string> out;
    for (const auto& p : pieces_)
      if (const auto* f = std::get_if<Field>(&p)) out.push_back(f->name);
    return out;
  }

  [[nodiscard]] constexpr bool has_time() const {
    for (const auto& p : pieces_)
      if (const auto* f = std::get_if<Field>(&p); f && f->time) return true;
    return false;
  }

  // arg(name) gives a field's value; time(spec) formats a strftime field. Names were
  // validated at load, so arg always has an answer.
  template <class ArgFn, class TimeFn>
  [[nodiscard]] constexpr std::string render(ArgFn&& arg, TimeFn&& time) const {
    std::string out;
    for (const auto& p : pieces_) {
      if (const auto* s = std::get_if<std::string>(&p)) {
        out += *s;
        continue;
      }
      const auto* f = std::get_if<Field>(&p);
      if (!f) continue;  // a piece is text or a field; text was handled above
      if (f->time) {
        out += time(*f->time);
        continue;
      }
      const Arg a = arg(f->name);
      out += pad(text_of(a, f->spec), f->spec, std::holds_alternative<json::Number>(a));
    }
    return out;
  }

 private:
  static constexpr std::expected<Field, std::string> parse_field(std::string_view body) {
    Field f;
    const auto colon = body.find(':');
    f.name = body.substr(0, colon);
    for (const char c : f.name)
      if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'))
        return std::unexpected{"bad field name \"" + f.name + "\""};
    if (colon == body.npos) return f;
    std::string_view spec = body.substr(colon + 1);
    if (spec.starts_with('%')) {
      if (!f.name.empty()) return std::unexpected{"a time spec takes no name"};
      f.time = std::string{spec};
      return f;
    }
    const auto align_of = [](char c) {
      return c == '<' ? Align::left : c == '>' ? Align::right : c == '^' ? Align::center : Align::none;
    };
    // [[fill]align]: the fill may be any one code point.
    std::size_t lead = 1;
    if (!spec.empty()) {
      const auto b = static_cast<unsigned char>(spec[0]);
      lead = b < 0x80 ? 1 : b >= 0xF0 ? 4 : b >= 0xE0 ? 3 : 2;
    }
    if (spec.size() > lead && align_of(spec[lead]) != Align::none) {
      std::u32string fill;
      for (const char32_t c : decode(spec.substr(0, lead))) fill.push_back(c);
      f.spec.fill = fill.empty() ? U' ' : fill[0];
      f.spec.align = align_of(spec[lead]);
      spec.remove_prefix(lead + 1);
    } else if (!spec.empty() && align_of(spec[0]) != Align::none) {
      f.spec.align = align_of(spec[0]);
      spec.remove_prefix(1);
    }
    if (spec.starts_with('0')) {
      f.spec.zero = true;
      spec.remove_prefix(1);
    }
    const auto digits = [&] {
      std::size_t n = 0, used = 0;
      while (used < spec.size() && spec[used] >= '0' && spec[used] <= '9' && n < 1000) n = n * 10 + std::size_t(spec[used++] - '0');
      spec.remove_prefix(used);
      return std::pair{n, used};
    };
    f.spec.width = digits().first;
    if (spec.starts_with('.')) {
      spec.remove_prefix(1);
      const auto [p, used] = digits();
      if (!used || p > 18) return std::unexpected{"bad precision"};
      f.spec.precision = static_cast<std::int32_t>(p);
    }
    if (spec == "f" || spec == "d" || spec == "s") spec = {};
    if (!spec.empty()) return std::unexpected{"unsupported format spec \"" + std::string{body.substr(colon + 1)} + "\""};
    return f;
  }

  static constexpr std::u32string decode(std::string_view s) {
    std::u32string out;
    for (std::size_t i = 0; i < s.size();) {
      const auto b = static_cast<unsigned char>(s[i]);
      const std::size_t n = b < 0x80 ? 1 : b >= 0xF0 ? 4 : b >= 0xE0 ? 3 : 2;
      char32_t c = n == 1 ? b : n == 2 ? b & 0x1Fu : n == 3 ? b & 0x0Fu : b & 0x07u;
      for (std::size_t k = 1; k < n && i + k < s.size(); ++k) c = c << 6 | (static_cast<unsigned char>(s[i + k]) & 0x3Fu);
      out.push_back(c);
      i += n;
    }
    return out;
  }

  static constexpr std::string text_of(const Arg& a, const Spec& spec) {
    if (const auto* s = std::get_if<std::string>(&a)) {
      if (!spec.precision) return *s;
      // A string precision keeps that many code points.
      std::string out;
      std::size_t kept = 0;
      for (std::size_t i = 0; i < s->size(); ++i) {
        if ((static_cast<unsigned char>((*s)[i]) & 0xC0) != 0x80 && kept++ == std::size_t(*spec.precision)) break;
        out.push_back((*s)[i]);
      }
      return out;
    }
    const auto* n = std::get_if<json::Number>(&a);
    if (!n) return {};  // an Arg is a string or a number; strings returned above
    return spec.precision ? fixed(*n, *spec.precision) : plain(*n);
  }

  // Strings align left and numbers right by default; zero padding goes after a sign.
  static constexpr std::string pad(std::string s, const Spec& spec, bool number) {
    const std::size_t len = code_points(s);
    if (len >= spec.width) return s;
    const std::size_t gap = spec.width - len;
    if (spec.zero && spec.align == Align::none && number) {
      const std::size_t at = s.starts_with('-') ? 1 : 0;
      s.insert(at, gap, '0');
      return s;
    }
    const Align a = spec.align != Align::none ? spec.align : number ? Align::right : Align::left;
    const std::size_t before = a == Align::right ? gap : a == Align::center ? gap / 2 : 0;
    std::string fill;
    put_utf8(fill, spec.fill);
    std::string out;
    for (std::size_t i = 0; i < before; ++i) out += fill;
    out += s;
    for (std::size_t i = before; i < gap; ++i) out += fill;
    return out;
  }

  std::vector<Piece> pieces_;
};

}  // namespace nbar::format
