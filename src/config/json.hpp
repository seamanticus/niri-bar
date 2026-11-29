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

// JSON with comments and trailing commas (JSONC), as Waybar reads its config.
namespace nbar::json {

// An exact decimal mantissa * 10^exponent, stored canonically (no trailing zeros in the
// mantissa, zero has exponent 0), so the defaulted == is numeric equality: 1, 1.0 and 10e-1
// are one value. Configs use integers and short decimals; 18 significant digits suffice.
class Number {
 public:
  constexpr Number() = default;  // zero, which is canonical with exponent 0
  // nullopt when the value needs more than 18 significant digits or |exponent| > 300.
  [[nodiscard]] static constexpr std::optional<Number> make(std::int64_t mantissa, std::int32_t exponent) {
    if (mantissa == 0) return Number{0, 0};
    while (mantissa % 10 == 0) mantissa /= 10, ++exponent;
    if (mantissa > max_mantissa || mantissa < -max_mantissa || exponent > 300 || exponent < -300)
      return std::nullopt;
    return Number{mantissa, exponent};
  }

  [[nodiscard]] constexpr std::int64_t mantissa() const { return m_; }
  [[nodiscard]] constexpr std::int32_t exponent() const { return e_; }

  // The value when it is a whole number that fits.
  [[nodiscard]] constexpr std::optional<std::int64_t> integer() const {
    if (e_ < 0) return std::nullopt;
    std::int64_t v = m_;
    for (std::int32_t i = 0; i < e_; ++i) {
      if (v > max_mantissa || v < -max_mantissa) return std::nullopt;
      v *= 10;
    }
    return v;
  }

  // Rounded half away from zero to `places` decimals, scaled: (1.25, 1) -> 13. For CSS alpha.
  [[nodiscard]] constexpr std::optional<std::int64_t> scaled(std::int32_t places) const {
    const std::int32_t e = e_ + places;
    if (e >= 0) return Number{m_, e}.integer();
    if (e < -18) return 0;  // |m| < 10^18, so the result is below one half
    std::int64_t p = 1;
    for (std::int32_t i = e; i < 0; ++i) p *= 10;
    const std::int64_t q = m_ / p, r = m_ % p;
    return q + (2 * (r < 0 ? -r : r) >= p ? (m_ < 0 ? -1 : 1) : 0);
  }

  friend constexpr bool operator==(Number, Number) = default;

 private:
  static constexpr std::int64_t max_mantissa = 999'999'999'999'999'999;
  constexpr Number(std::int64_t m, std::int32_t e) : m_{m}, e_{e} {}
  std::int64_t m_ = 0;
  std::int32_t e_ = 0;
};

struct Member;

// A parsed value and where it began in the source (1-based line and byte column). The
// position is diagnostics only: == compares values.
struct Value {
  using Array = std::vector<Value>;
  using Object = std::vector<Member>;  // in source order; duplicate keys are rejected
  std::variant<std::nullptr_t, bool, Number, std::string, Array, Object> v;
  std::uint32_t line = 0, column = 0;

  [[nodiscard]] constexpr const Object* object() const { return std::get_if<Object>(&v); }
  [[nodiscard]] constexpr const Array* array() const { return std::get_if<Array>(&v); }
  [[nodiscard]] constexpr const std::string* string() const { return std::get_if<std::string>(&v); }
  [[nodiscard]] constexpr const bool* boolean() const { return std::get_if<bool>(&v); }
  [[nodiscard]] constexpr const Number* number() const { return std::get_if<Number>(&v); }
  [[nodiscard]] constexpr const Value* find(std::string_view key) const;

  friend constexpr bool operator==(const Value& a, const Value& b) { return a.v == b.v; }
};

struct Member {
  std::string key;
  Value value;
  friend constexpr bool operator==(const Member&, const Member&) = default;
};

constexpr const Value* Value::find(std::string_view key) const {
  if (const auto* o = object())
    for (const auto& m : *o)
      if (m.key == key) return &m.value;
  return nullptr;
}

struct Error {
  std::uint32_t line, column;
  std::string message;
  friend constexpr bool operator==(const Error&, const Error&) = default;
};

namespace detail {

class Parser {
 public:
  constexpr explicit Parser(std::string_view s) : s_{s} {}

  constexpr std::expected<Value, Error> document() {
    auto v = value(0);
    if (!v) return v;
    if (const auto e = skip(); e) return std::unexpected{*e};
    if (at_ != s_.size()) return fail("unexpected text after the value");
    return v;
  }

 private:
  static constexpr int max_depth = 16;  // Waybar configs nest about 5 deep; also bounds constexpr recursion

  [[nodiscard]] constexpr std::unexpected<Error> fail(std::string_view why) const {
    return std::unexpected{Error{line_, static_cast<std::uint32_t>(at_ - line_start_ + 1), std::string{why}}};
  }
  [[nodiscard]] constexpr bool more() const { return at_ < s_.size(); }
  [[nodiscard]] constexpr char peek() const { return more() ? s_[at_] : '\0'; }
  constexpr void advance() {
    if (s_[at_] == '\n') ++line_, line_start_ = at_ + 1;
    ++at_;
  }

  // Whitespace and comments; an unterminated block comment is an error.
  constexpr std::optional<Error> skip() {
    while (more()) {
      const char c = peek();
      if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
        advance();
      } else if (s_.substr(at_).starts_with("//")) {
        while (more() && peek() != '\n') advance();
      } else if (s_.substr(at_).starts_with("/*")) {
        const auto start = fail("unterminated comment").error();
        advance(), advance();
        while (more() && !s_.substr(at_).starts_with("*/")) advance();
        if (!more()) return start;
        advance(), advance();
      } else {
        break;
      }
    }
    return std::nullopt;
  }

  constexpr std::expected<Value, Error> value(int depth) {
    if (const auto e = skip(); e) return std::unexpected{*e};
    if (depth > max_depth) return fail("nesting deeper than 16 levels");
    Value v{nullptr, line_, static_cast<std::uint32_t>(at_ - line_start_ + 1)};
    const char c = peek();
    if (c == '{') return object(std::move(v), depth);
    if (c == '[') return array(std::move(v), depth);
    if (c == '"') {
      auto s = string();
      if (!s) return std::unexpected{s.error()};
      v.v = std::move(*s);
      return v;
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
      auto n = number();
      if (!n) return std::unexpected{n.error()};
      v.v = *n;
      return v;
    }
    if (s_.substr(at_).starts_with("true")) {
      v.v = true;
      at_ += 4;
      return v;
    }
    if (s_.substr(at_).starts_with("false")) {
      v.v = false;
      at_ += 5;
      return v;
    }
    if (s_.substr(at_).starts_with("null")) {
      at_ += 4;
      return v;
    }
    return fail(more() ? "expected a value" : "unexpected end of input");
  }

  constexpr std::expected<Value, Error> array(Value v, int depth) {
    advance();
    Value::Array items;
    for (;;) {
      if (const auto e = skip(); e) return std::unexpected{*e};
      if (peek() == ']') break;
      auto item = value(depth + 1);
      if (!item) return item;
      items.push_back(std::move(*item));
      if (const auto e = skip(); e) return std::unexpected{*e};
      if (peek() == ',') advance();
      else if (peek() != ']') return fail("expected ',' or ']'");
    }
    advance();
    v.v = std::move(items);
    return v;
  }

  constexpr std::expected<Value, Error> object(Value v, int depth) {
    advance();
    Value::Object members;
    for (;;) {
      if (const auto e = skip(); e) return std::unexpected{*e};
      if (peek() == '}') break;
      if (peek() != '"') return fail("expected a key in double quotes");
      const auto key_at = fail("").error();
      auto key = string();
      if (!key) return std::unexpected{key.error()};
      for (const auto& m : members)
        if (m.key == *key) return std::unexpected{Error{key_at.line, key_at.column, "duplicate key \"" + *key + "\""}};
      if (const auto e = skip(); e) return std::unexpected{*e};
      if (peek() != ':') return fail("expected ':'");
      advance();
      auto item = value(depth + 1);
      if (!item) return item;
      members.push_back({std::move(*key), std::move(*item)});
      if (const auto e = skip(); e) return std::unexpected{*e};
      if (peek() == ',') advance();
      else if (peek() != '}') return fail("expected ',' or '}'");
    }
    advance();
    v.v = std::move(members);
    return v;
  }

  static constexpr void put_utf8(std::string& out, char32_t c) {
    const auto b = [&](std::uint32_t x) { out.push_back(static_cast<char>(x)); };
    if (c < 0x80) b(c);
    else if (c < 0x800) b(0xC0 | c >> 6), b(0x80 | (c & 0x3F));
    else if (c < 0x10000) b(0xE0 | c >> 12), b(0x80 | (c >> 6 & 0x3F)), b(0x80 | (c & 0x3F));
    else b(0xF0 | c >> 18), b(0x80 | (c >> 12 & 0x3F)), b(0x80 | (c >> 6 & 0x3F)), b(0x80 | (c & 0x3F));
  }

  constexpr std::optional<std::uint32_t> hex4() {
    std::uint32_t v = 0;
    for (int i = 0; i < 4; ++i, advance()) {
      const char c = peek();
      const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
      if (d < 0) return std::nullopt;
      v = v << 4 | static_cast<std::uint32_t>(d);
    }
    return v;
  }

  // Raw UTF-8 passes through unchecked; text is decoded where it is drawn.
  constexpr std::expected<std::string, Error> string() {
    advance();
    std::string out;
    for (;;) {
      if (!more()) return fail("unterminated string");
      const char c = peek();
      if (c == '"') break;
      if (c == '\n') return fail("line break inside a string");
      if (static_cast<unsigned char>(c) < 0x20) return fail("control character inside a string");
      if (c != '\\') {
        out.push_back(c);
        advance();
        continue;
      }
      advance();
      const char e = peek();
      constexpr std::string_view from = "\"\\/bfnrt", to = "\"\\/\b\f\n\r\t";
      if (const auto i = from.find(e); e && i != from.npos) {
        out.push_back(to[i]);
        advance();
      } else if (e == 'u') {
        advance();
        auto hi = hex4();
        if (!hi) return fail("bad \\u escape");
        char32_t cp = *hi;
        if (*hi >= 0xD800 && *hi < 0xDC00) {
          if (!s_.substr(at_).starts_with("\\u")) return fail("unpaired surrogate");
          advance(), advance();
          auto lo = hex4();
          if (!lo || *lo < 0xDC00 || *lo >= 0xE000) return fail("unpaired surrogate");
          cp = 0x10000 + ((*hi - 0xD800) << 10) + (*lo - 0xDC00);
        } else if (*hi >= 0xDC00 && *hi < 0xE000) {
          return fail("unpaired surrogate");
        }
        put_utf8(out, cp);
      } else {
        return fail("unknown escape");
      }
    }
    advance();
    return out;
  }

  constexpr std::expected<Number, Error> number() {
    const auto start = fail("number out of range").error();
    const bool negative = peek() == '-';
    if (negative) advance();
    if (!(peek() >= '0' && peek() <= '9')) return fail("expected a digit");
    if (peek() == '0' && at_ + 1 < s_.size() && s_[at_ + 1] >= '0' && s_[at_ + 1] <= '9')
      return fail("leading zero");
    std::int64_t m = 0;
    std::int32_t exp = 0;
    bool overflow = false;
    const auto digit = [&](bool fraction) {
      const int d = peek() - '0';
      if (m <= (999'999'999'999'999'999 - d) / 10) {
        m = m * 10 + d;
        if (fraction) --exp;
      } else {
        // Past 18 digits: only zeros keep the value exact.
        if (d != 0) overflow = true;
        if (!fraction) ++exp;
      }
      advance();
    };
    while (peek() >= '0' && peek() <= '9') digit(false);
    if (peek() == '.') {
      advance();
      if (!(peek() >= '0' && peek() <= '9')) return fail("expected a digit after '.'");
      while (peek() >= '0' && peek() <= '9') digit(true);
    }
    if (peek() == 'e' || peek() == 'E') {
      advance();
      bool neg = false;
      if (peek() == '+' || peek() == '-') neg = peek() == '-', advance();
      if (!(peek() >= '0' && peek() <= '9')) return fail("expected a digit in the exponent");
      std::int32_t e = 0;
      while (peek() >= '0' && peek() <= '9') {
        if (e < 10000) e = e * 10 + (peek() - '0');
        advance();
      }
      exp += neg ? -e : e;
    }
    const auto n = overflow ? std::nullopt : Number::make(negative ? -m : m, exp);
    if (!n) return std::unexpected{start};
    return *n;
  }

  std::string_view s_;
  std::size_t at_ = 0, line_start_ = 0;
  std::uint32_t line_ = 1;
};

}  // namespace detail

[[nodiscard]] constexpr std::expected<Value, Error> parse(std::string_view text) {
  return detail::Parser{text}.document();
}

}  // namespace nbar::json
