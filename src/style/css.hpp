#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "config/json.hpp"
#include "paint.hpp"

// The subset of GTK CSS that Waybar styles use. Selectors: *, element, #id, .class, :hover,
// :not(compound), descendant and child combinators, lists. Properties: colours, a two-stop
// linear-gradient, borders, border-radius, margin, padding, min-width and fonts. Animations
// and transitions are skipped, as are box-shadow / text-shadow when they are none.
namespace nbar::style {

using paint::Rgba;
using Diagnostic = json::Error;

enum class Direction : std::uint8_t { to_bottom, to_top, to_right, to_left };

struct Gradient {
  Rgba from, to;
  Direction direction = Direction::to_bottom;
  friend constexpr bool operator==(Gradient, Gradient) = default;
};

struct Edges {
  std::int32_t top = 0, right = 0, bottom = 0, left = 0;
  friend constexpr bool operator==(Edges, Edges) = default;
};

// Resolved style of one node. Colour and the font inherit; the rest starts from the
// defaults below on every node.
struct Style {
  Rgba color{0xFF, 0xFF, 0xFF, 0xFF};
  Rgba background{0, 0, 0, 0};
  std::optional<Gradient> background_image;
  Edges border_width;
  std::array<std::optional<Rgba>, 4> border_color;  // top, right, bottom, left; unset: color
  std::int32_t border_radius = 0;
  Edges margin, padding;
  std::int32_t min_width = 0;
  std::vector<std::string> font_family;
  std::int32_t font_size = 16;  // px
  std::int32_t font_weight = 400;
  friend constexpr bool operator==(const Style&, const Style&) = default;
};

// A node of the bar's widget tree: window#niri-bar, box#modules-right, box#workspaces,
// button.active, label#clock, label#custom-crypto, tooltip.
struct Node {
  std::string_view element;
  std::string_view id;
  std::vector<std::string_view> classes;
  bool hover = false;
};

struct Compound {
  std::string element;  // empty: any
  std::string id;
  std::vector<std::string> classes;
  std::vector<Compound> negated;  // :not(...)
  bool hover = false;
  friend constexpr bool operator==(const Compound&, const Compound&) = default;
};

enum class Combinator : std::uint8_t { descendant, child };

struct Selector {
  std::vector<Compound> parts;            // left to right; the last one is the subject
  std::vector<Combinator> combinators;    // between parts: combinators[i] joins parts[i] and parts[i + 1]
  friend constexpr bool operator==(const Selector&, const Selector&) = default;
};

enum class Property : std::uint8_t {
  color, background_color, background_image,
  border_top_width, border_right_width, border_bottom_width, border_left_width,
  border_top_color, border_right_color, border_bottom_color, border_left_color,
  border_radius,
  margin_top, margin_right, margin_bottom, margin_left,
  padding_top, padding_right, padding_bottom, padding_left,
  min_width, font_family, font_size, font_weight,
};

using Value = std::variant<Rgba, std::optional<Rgba>, std::optional<Gradient>, std::int32_t, std::vector<std::string>>;

struct Declaration {
  Property property;
  Value value;
  friend constexpr bool operator==(const Declaration&, const Declaration&) = default;
};

struct Rule {
  Selector selector;
  std::uint32_t specificity;  // ids << 16 | classes and pseudo-classes << 8 | elements
  std::uint32_t order;        // source order, the tie breaker
  std::vector<Declaration> declarations;
};

[[nodiscard]] constexpr std::uint32_t specificity(const Compound& c) {
  std::uint32_t s = (c.id.empty() ? 0u : 1u << 16) + (static_cast<std::uint32_t>(c.classes.size()) + c.hover) * (1u << 8) +
                    (c.element.empty() ? 0u : 1u);
  for (const auto& n : c.negated) s += specificity(n);
  return s;
}

[[nodiscard]] constexpr bool matches(const Compound& c, const Node& n) {
  if (!c.element.empty() && c.element != n.element) return false;
  if (!c.id.empty() && c.id != n.id) return false;
  if (c.hover && !n.hover) return false;
  for (const auto& cls : c.classes)
    if (std::ranges::find(n.classes, std::string_view{cls}) == n.classes.end()) return false;
  for (const auto& neg : c.negated)
    if (matches(neg, n)) return false;
  return true;
}

namespace detail {
// Does parts[0..=k] match with parts[k] on path[i]?
constexpr bool match_from(const Selector& s, std::size_t k, std::span<const Node> path, std::size_t i) {
  if (!matches(s.parts[k], path[i])) return false;
  if (k == 0) return true;
  if (s.combinators[k - 1] == Combinator::child) return i > 0 && match_from(s, k - 1, path, i - 1);
  for (std::size_t j = i; j-- > 0;)
    if (match_from(s, k - 1, path, j)) return true;
  return false;
}
}  // namespace detail

// path runs from the root to the node being styled.
[[nodiscard]] constexpr bool matches(const Selector& s, std::span<const Node> path) {
  return !path.empty() && !s.parts.empty() && detail::match_from(s, s.parts.size() - 1, path, path.size() - 1);
}

constexpr void apply(Style& s, const Declaration& d) {
  const auto rgba = [&] { return std::get_if<Rgba>(&d.value); };
  const auto opt_rgba = [&] { return std::get_if<std::optional<Rgba>>(&d.value); };
  const auto length = [&] { return std::get_if<std::int32_t>(&d.value); };
  const auto set_len = [&](std::int32_t& field) {
    const auto* v = length();
    if (!v) std::terminate();  // the parser pairs each property with its value type
    field = *v;
  };
  const auto set_border_color = [&](std::size_t side) {
    const auto* v = opt_rgba();
    if (!v) std::terminate();
    s.border_color[side] = *v;
  };
  switch (d.property) {
    case Property::color:
    case Property::background_color: {
      const auto* v = rgba();
      if (!v) std::terminate();
      (d.property == Property::color ? s.color : s.background) = *v;
      return;
    }
    case Property::background_image: {
      const auto* v = std::get_if<std::optional<Gradient>>(&d.value);
      if (!v) std::terminate();
      s.background_image = *v;
      return;
    }
    case Property::border_top_width: return set_len(s.border_width.top);
    case Property::border_right_width: return set_len(s.border_width.right);
    case Property::border_bottom_width: return set_len(s.border_width.bottom);
    case Property::border_left_width: return set_len(s.border_width.left);
    case Property::border_top_color: return set_border_color(0);
    case Property::border_right_color: return set_border_color(1);
    case Property::border_bottom_color: return set_border_color(2);
    case Property::border_left_color: return set_border_color(3);
    case Property::border_radius: return set_len(s.border_radius);
    case Property::margin_top: return set_len(s.margin.top);
    case Property::margin_right: return set_len(s.margin.right);
    case Property::margin_bottom: return set_len(s.margin.bottom);
    case Property::margin_left: return set_len(s.margin.left);
    case Property::padding_top: return set_len(s.padding.top);
    case Property::padding_right: return set_len(s.padding.right);
    case Property::padding_bottom: return set_len(s.padding.bottom);
    case Property::padding_left: return set_len(s.padding.left);
    case Property::min_width: return set_len(s.min_width);
    case Property::font_size: return set_len(s.font_size);
    case Property::font_weight: return set_len(s.font_weight);
    case Property::font_family: {
      const auto* v = std::get_if<std::vector<std::string>>(&d.value);
      if (!v) std::terminate();
      s.font_family = *v;
      return;
    }
  }
}

class Stylesheet {
 public:
  [[nodiscard]] constexpr const std::vector<Rule>& rules() const { return rules_; }
  // Whether any rule depends on :hover, so a hover change can change what is drawn.
  [[nodiscard]] constexpr bool uses_hover() const {
    const auto any = [](this const auto& self, const Compound& c) -> bool {
      if (c.hover) return true;
      for (const auto& n : c.negated)
        if (self(n)) return true;
      return false;
    };
    for (const auto& r : rules_)
      for (const auto& p : r.selector.parts)
        if (any(p)) return true;
    return false;
  }

  // defaults' rules placed before this sheet's, so every rule here wins a specificity tie.
  [[nodiscard]] constexpr Stylesheet under(const Stylesheet& defaults) const {
    Stylesheet out;
    out.rules_ = defaults.rules_;
    const auto shift = static_cast<std::uint32_t>(out.rules_.size());
    for (auto r : rules_) {
      r.order += shift;
      out.rules_.push_back(std::move(r));
    }
    return out;
  }

  // The style of path.back(): its parent's inherited properties, then every matching
  // rule from lowest to highest (specificity, order).
  [[nodiscard]] constexpr Style computed(std::span<const Node> path) const {
    Style inherited;
    for (std::size_t i = 0; i < path.size(); ++i) {
      Style s;
      s.color = inherited.color;
      s.font_family = inherited.font_family;
      s.font_size = inherited.font_size;
      s.font_weight = inherited.font_weight;
      std::vector<const Rule*> hits;
      for (const auto& r : rules_)
        if (matches(r.selector, path.first(i + 1))) hits.push_back(&r);
      std::ranges::sort(hits, {}, [](const Rule* r) { return std::pair{r->specificity, r->order}; });
      for (const Rule* r : hits)
        for (const auto& d : r->declarations) apply(s, d);
      inherited = std::move(s);
    }
    return inherited;
  }

 private:
  friend class Parser;
  std::vector<Rule> rules_;
};

namespace detail {

[[nodiscard]] constexpr bool is_ident_char(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
         static_cast<unsigned char>(c) >= 0x80;
}
[[nodiscard]] constexpr bool is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }

[[nodiscard]] constexpr std::string_view trim(std::string_view s) {
  while (!s.empty() && is_space(s.front())) s.remove_prefix(1);
  while (!s.empty() && is_space(s.back())) s.remove_suffix(1);
  return s;
}

[[nodiscard]] constexpr std::string lower(std::string_view s) {
  std::string out{s};
  for (auto& c : out)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return out;
}

// Splits on whitespace (and on commas when `commas`) outside parentheses and quotes.
[[nodiscard]] constexpr std::vector<std::string_view> split(std::string_view s, bool commas) {
  std::vector<std::string_view> out;
  int depth = 0;
  char quote = 0;
  std::size_t start = 0;
  const auto cut = [&](std::size_t end) {
    if (const auto t = trim(s.substr(start, end - start)); !t.empty()) out.push_back(t);
  };
  for (std::size_t i = 0; i < s.size(); ++i) {
    const char c = s[i];
    if (quote) {
      if (c == quote) quote = 0;
    } else if (c == '\'' || c == '"') {
      quote = c;
    } else if (c == '(') {
      ++depth;
    } else if (c == ')') {
      --depth;
    } else if (depth == 0 && (commas ? c == ',' : is_space(c))) {
      cut(i);
      start = i + 1;
    }
  }
  cut(s.size());
  return out;
}

}  // namespace detail

// Parses a stylesheet. Syntax errors, undefined @colours and bad values of supported
// properties are errors; unsupported properties and at-rules are warnings.
class Parser {
 public:
  constexpr Parser(std::string_view text, std::vector<Diagnostic>& warnings) : s_{text}, warnings_{warnings} {}

  constexpr std::expected<Stylesheet, Diagnostic> parse() {
    Stylesheet sheet;
    for (;;) {
      if (auto e = skip()) return std::unexpected{*e};
      if (at_ == s_.size()) return sheet;
      if (s_[at_] == '@') {
        if (auto e = at_rule()) return std::unexpected{*e};
        continue;
      }
      const auto where = here();
      const auto brace = find('{');
      if (!brace) return std::unexpected{at(where, "expected '{' after the selector")};
      auto selectors = selector_list(s_.substr(at_, *brace - at_), where);
      if (!selectors) return std::unexpected{selectors.error()};
      move_to(*brace + 1);
      auto decls = declarations();
      if (!decls) return std::unexpected{decls.error()};
      for (auto& sel : *selectors) {
        std::uint32_t spec = 0;
        for (const auto& p : sel.parts) spec += specificity(p);
        sheet.rules_.push_back({std::move(sel), spec, order_++, *decls});
      }
    }
  }

 private:
  [[nodiscard]] constexpr Diagnostic here() const {
    return {line_, static_cast<std::uint32_t>(at_ - line_start_ + 1), {}};
  }
  [[nodiscard]] static constexpr Diagnostic at(Diagnostic where, std::string why) {
    where.message = std::move(why);
    return where;
  }
  [[nodiscard]] constexpr std::unexpected<Diagnostic> fail(Diagnostic where, std::string why) const {
    return std::unexpected{at(std::move(where), std::move(why))};
  }
  constexpr void move_to(std::size_t target) {
    for (; at_ < target && at_ < s_.size(); ++at_)
      if (s_[at_] == '\n') ++line_, line_start_ = at_ + 1;
  }

  // Whitespace and comments.
  constexpr std::optional<Diagnostic> skip() {
    for (;;) {
      while (at_ < s_.size() && detail::is_space(s_[at_])) move_to(at_ + 1);
      if (!s_.substr(at_).starts_with("/*")) return std::nullopt;
      auto where = here();
      const auto end = s_.find("*/", at_ + 2);
      if (end == s_.npos) return at(where, "unterminated comment");
      move_to(end + 2);
    }
  }

  // The next `c` at this nesting level, outside strings and comments.
  [[nodiscard]] constexpr std::optional<std::size_t> find(char c) const {
    char quote = 0;
    for (std::size_t i = at_; i < s_.size(); ++i) {
      const char x = s_[i];
      if (quote) {
        if (x == quote) quote = 0;
      } else if (x == '\'' || x == '"') {
        quote = x;
      } else if (s_.substr(i).starts_with("/*")) {
        const auto end = s_.find("*/", i + 2);
        if (end == s_.npos) return std::nullopt;
        i = end + 1;
      } else if (x == c) {
        return i;
      } else if (x == '{' || x == '}' || (c == ';' && x == '}')) {
        return std::nullopt;
      }
    }
    return std::nullopt;
  }

  // Skips a balanced { ... } starting at the next '{'.
  constexpr std::optional<Diagnostic> skip_block() {
    auto where = here();
    int depth = 0;
    while (at_ < s_.size()) {
      if (s_.substr(at_).starts_with("/*")) {
        const auto end = s_.find("*/", at_ + 2);
        if (end == s_.npos) break;
        move_to(end + 2);
        continue;
      }
      const char c = s_[at_];
      move_to(at_ + 1);
      if (c == '{') ++depth;
      else if (c == '}' && --depth == 0) return std::nullopt;
    }
    return at(where, "unterminated block");
  }

  constexpr std::optional<Diagnostic> at_rule() {
    auto where = here();
    std::size_t end = at_ + 1;
    while (end < s_.size() && detail::is_ident_char(s_[end])) ++end;
    const auto name = s_.substr(at_ + 1, end - at_ - 1);
    if (name == "define-color") {
      move_to(end);
      const auto semi = find(';');
      if (!semi) return at(where, "expected ';' after @define-color");
      const auto parts = detail::split(s_.substr(at_, *semi - at_), false);
      if (parts.size() < 2) return at(where, "expected @define-color NAME COLOUR");
      std::string text;
      for (std::size_t i = 1; i < parts.size(); ++i) text += std::string{parts[i]} + (i + 1 < parts.size() ? " " : "");
      auto c = color(text, where);
      if (!c) return c.error();
      colors_.emplace_back(std::string{parts[0]}, *c);
      move_to(*semi + 1);
      return std::nullopt;
    }
    if (name == "keyframes" || name == "-webkit-keyframes") return skip_block();  // animations are not drawn
    where.message = "@" + std::string{name} + " is not supported and is skipped";
    warnings_.push_back(where);
    const auto semi = find(';');
    const auto brace = find('{');
    if (brace && (!semi || *brace < *semi)) return skip_block();
    if (!semi) return at(where, "expected ';'");
    move_to(*semi + 1);
    return std::nullopt;
  }

  constexpr std::expected<Compound, Diagnostic> compound(std::string_view s, const Diagnostic& where) {
    Compound c;
    std::size_t i = 0;
    const auto ident = [&] {
      const std::size_t start = i;
      while (i < s.size() && detail::is_ident_char(s[i])) ++i;
      return std::string{s.substr(start, i - start)};
    };
    if (i < s.size() && s[i] == '*') ++i;
    else if (i < s.size() && detail::is_ident_char(s[i])) c.element = ident();
    while (i < s.size()) {
      const char k = s[i++];
      if (k == '#' || k == '.') {
        auto name = ident();
        if (name.empty()) return fail(where, std::string{"expected a name after '"} + k + "'");
        if (k == '#') c.id = std::move(name);
        else c.classes.push_back(std::move(name));
      } else if (k == ':') {
        const auto pseudo = ident();
        if (pseudo == "hover") {
          c.hover = true;
        } else if (pseudo == "not" && i < s.size() && s[i] == '(') {
          const auto close = s.find(')', i);
          if (close == s.npos) return fail(where, "expected ')' after :not(");
          auto inner = compound(detail::trim(s.substr(i + 1, close - i - 1)), where);
          if (!inner) return inner;
          c.negated.push_back(std::move(*inner));
          i = close + 1;
        } else {
          return fail(where, "unsupported pseudo-class :" + pseudo);
        }
      } else {
        return fail(where, std::string{"unexpected '"} + k + "' in a selector");
      }
    }
    return c;
  }

  constexpr std::expected<std::vector<Selector>, Diagnostic> selector_list(std::string_view text,
                                                                           const Diagnostic& where) {
    std::vector<Selector> out;
    const auto items = detail::split(text, true);
    int depth = 0;
    std::size_t commas = 0;
    for (const char c : text) {
      depth += c == '(' ? 1 : c == ')' ? -1 : 0;
      commas += depth == 0 && c == ',';
    }
    if (items.size() != commas + 1) return fail(where, "empty selector");  // "a, {" or "a,,b"
    for (const auto item : items) {
      Selector sel;
      bool child = false;
      for (const auto token : detail::split(item, false)) {
        // '>' may stand alone or touch its neighbours: "a > b", "a>b".
        std::string_view rest = token;
        while (!rest.empty()) {
          if (rest.front() == '>') {
            child = true;
            rest.remove_prefix(1);
            continue;
          }
          const auto gt = rest.find('>');
          auto c = compound(rest.substr(0, gt), where);
          if (!c) return std::unexpected{c.error()};
          if (!sel.parts.empty()) sel.combinators.push_back(child ? Combinator::child : Combinator::descendant);
          else if (child) return fail(where, "a selector cannot start with '>'");
          sel.parts.push_back(std::move(*c));
          child = false;
          rest = gt == rest.npos ? std::string_view{} : rest.substr(gt);
        }
      }
      if (sel.parts.empty() || child) return fail(where, "empty selector");
      out.push_back(std::move(sel));
    }
    if (out.empty()) return fail(where, "empty selector");
    return out;
  }

  constexpr std::expected<std::vector<Declaration>, Diagnostic> declarations() {
    std::vector<Declaration> out;
    for (;;) {
      if (auto e = skip()) return std::unexpected{*e};
      if (at_ == s_.size()) return fail(here(), "expected '}'");
      if (s_[at_] == '}') {
        move_to(at_ + 1);
        return out;
      }
      if (s_[at_] == ';') {
        move_to(at_ + 1);
        continue;
      }
      const auto where = here();
      const auto colon = find(':');
      if (!colon) return fail(where, "expected ':' in a declaration");
      const auto name = detail::lower(detail::trim(s_.substr(at_, *colon - at_)));
      move_to(*colon + 1);
      auto semi = find(';');
      auto close = find('}');
      if (!close) return fail(where, "expected '}'");
      const std::size_t end = semi && *semi < *close ? *semi : *close;
      // Comments inside values are removed before reading them.
      std::string value;
      for (std::size_t i = at_; i < end; ++i) {
        if (s_.substr(i).starts_with("/*")) {
          i = s_.find("*/", i + 2) + 1;
          value.push_back(' ');
        } else {
          value.push_back(s_[i]);
        }
      }
      move_to(end);
      if (auto e = declaration(name, detail::trim(value), where, out)) return std::unexpected{*e};
    }
  }

  // --- values ---

  [[nodiscard]] static constexpr int hex(char c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
  }

  constexpr std::expected<Rgba, Diagnostic> color(std::string_view text, const Diagnostic& where) const {
    const auto t = detail::trim(text);
    const auto bad = [&] { return fail(where, "not a colour: \"" + std::string{t} + "\""); };
    if (t.starts_with('@')) {
      for (auto it = colors_.rbegin(); it != colors_.rend(); ++it)
        if (it->first == t.substr(1)) return it->second;
      return fail(where, "undefined colour " + std::string{t});
    }
    if (t.starts_with('#')) {
      const auto h = t.substr(1);
      if (h.size() != 3 && h.size() != 4 && h.size() != 6 && h.size() != 8) return bad();
      std::array<std::uint8_t, 4> c{0, 0, 0, 255};
      const bool shorthand = h.size() <= 4;
      for (std::size_t i = 0; i < (shorthand ? h.size() : h.size() / 2); ++i) {
        const int hi = hex(h[shorthand ? i : 2 * i]), lo = hex(h[shorthand ? i : 2 * i + 1]);
        if (hi < 0 || lo < 0) return bad();
        c[i] = static_cast<std::uint8_t>(hi * 16 + lo);
      }
      return Rgba{c[0], c[1], c[2], c[3]};
    }
    const auto lt = detail::lower(t);
    if (lt == "transparent") return Rgba{0, 0, 0, 0};
    if (lt == "black") return Rgba{0, 0, 0, 255};
    if (lt == "white") return Rgba{255, 255, 255, 255};
    const bool has_alpha = lt.starts_with("rgba(");
    if ((has_alpha || lt.starts_with("rgb(")) && lt.ends_with(')')) {
      const auto args = detail::split(t.substr(has_alpha ? 5 : 4, t.size() - (has_alpha ? 6 : 5)), true);
      if (args.size() != (has_alpha ? 4u : 3u)) return bad();
      std::array<std::uint8_t, 4> c{0, 0, 0, 255};
      for (std::size_t i = 0; i < args.size(); ++i) {
        const auto n = json::parse(args[i]);
        if (!n || !n->number()) return bad();
        const auto& num = *n->number();
        if (num.mantissa() > 1'000'000'000 || num.mantissa() < -1'000'000'000) return bad();
        // Channels are 0..255 integers; alpha is 0..1, scaled to 0..255 rounding half up.
        const auto v = i < 3 ? num.integer() : json::Number::make(num.mantissa() * 255, num.exponent())
                                                   .and_then([](json::Number x) { return x.scaled(0); });
        if (!v || *v < 0 || *v > 255) return bad();
        c[i] = static_cast<std::uint8_t>(*v);
      }
      return Rgba{c[0], c[1], c[2], c[3]};
    }
    return bad();
  }

  constexpr std::expected<std::int32_t, Diagnostic> length(std::string_view t, const Diagnostic& where,
                                                           bool negative_ok) const {
    const auto bad = [&] { return fail(where, "not a length in px: \"" + std::string{t} + "\""); };
    const bool px = t.ends_with("px");
    const auto digits = px ? t.substr(0, t.size() - 2) : t;
    const auto n = json::parse(digits);
    if (!n || !n->number() || !digits.size() || detail::is_space(digits.back())) return bad();
    const auto v = n->number()->scaled(0);
    if (!v || (!px && *v != 0) || *v > 10000 || *v < (negative_ok ? -10000 : 0)) return bad();
    return static_cast<std::int32_t>(*v);
  }

  constexpr std::expected<std::optional<Gradient>, Diagnostic> image(std::string_view t, const Diagnostic& where) const {
    if (detail::lower(t) == "none") return std::optional<Gradient>{};
    if (!detail::lower(t).starts_with("linear-gradient(") || !t.ends_with(')'))
      return fail(where, "only none and linear-gradient() are supported: \"" + std::string{t} + "\"");
    auto args = detail::split(t.substr(16, t.size() - 17), true);
    Gradient g;
    if (!args.empty() && detail::lower(args[0]).starts_with("to ")) {
      const auto dir = detail::lower(detail::trim(args[0].substr(3)));
      if (dir == "bottom") g.direction = Direction::to_bottom;
      else if (dir == "top") g.direction = Direction::to_top;
      else if (dir == "right") g.direction = Direction::to_right;
      else if (dir == "left") g.direction = Direction::to_left;
      else return fail(where, "unsupported gradient direction \"" + dir + "\"");
      args.erase(args.begin());
    }
    if (args.size() != 2) return fail(where, "linear-gradient() needs exactly two colours");
    auto from = color(args[0], where);
    auto to = color(args[1], where);
    if (!from) return std::unexpected{from.error()};
    if (!to) return std::unexpected{to.error()};
    g.from = *from, g.to = *to;
    return std::optional{g};
  }

  // Expands 1 to 4 values to top, right, bottom, left.
  static constexpr std::optional<std::array<std::string_view, 4>> sides(std::span<const std::string_view> v) {
    switch (v.size()) {
      case 1: return std::array{v[0], v[0], v[0], v[0]};
      case 2: return std::array{v[0], v[1], v[0], v[1]};
      case 3: return std::array{v[0], v[1], v[2], v[1]};
      case 4: return std::array{v[0], v[1], v[2], v[3]};
      default: return std::nullopt;
    }
  }

  // Side i (top, right, bottom, left) of a four-sided property, by table: no integer becomes a Property.
  static constexpr Property side(Property top, std::size_t i) {
    using enum Property;
    constexpr std::array<std::array<Property, 4>, 4> groups{{
        {border_top_width, border_right_width, border_bottom_width, border_left_width},
        {border_top_color, border_right_color, border_bottom_color, border_left_color},
        {margin_top, margin_right, margin_bottom, margin_left},
        {padding_top, padding_right, padding_bottom, padding_left},
    }};
    for (const auto& g : groups)
      if (g[0] == top && i < 4) return g[i];
    std::terminate();  // only called with a group's top member and i < 4
  }

  // A border shorthand: any of width, style, colour in any order; style none means width 0.
  constexpr std::optional<Diagnostic> border(std::string_view value, std::size_t first, std::size_t count,
                                             const Diagnostic& where, std::vector<Declaration>& out) const {
    std::int32_t width = 0;
    std::optional<Rgba> col;
    bool none = false;
    for (const auto token : detail::split(value, false)) {
      const auto lt = detail::lower(token);
      if (lt == "none" || lt == "hidden") {
        none = true;
      } else if (lt == "solid" || lt == "dashed" || lt == "dotted" || lt == "double") {
        // drawn as solid
      } else if (auto w = length(token, where, false)) {
        width = *w;
      } else if (auto c = color(token, where)) {
        col = *c;
      } else {
        return Diagnostic{where.line, where.column, "not a border: \"" + std::string{value} + "\""};
      }
    }
    for (std::size_t i = first; i < first + count; ++i) {
      out.push_back({side(Property::border_top_width, i), none ? 0 : width});
      out.push_back({side(Property::border_top_color, i), col});
    }
    return std::nullopt;
  }

  constexpr std::optional<Diagnostic> declaration(const std::string& name, std::string_view value,
                                                  const Diagnostic& where, std::vector<Declaration>& out) {
    if (value.ends_with("!important")) {
      value = detail::trim(value.substr(0, value.size() - 10));
      warnings_.push_back({where.line, where.column, "!important is ignored on " + name});
    }
    const auto err = [](const Diagnostic& d) { return std::optional{d}; };
    const auto values = detail::split(value, false);
    const auto lower_value = detail::lower(value);

    if (name.starts_with("animation") || name.starts_with("transition") || name.starts_with("-gtk-") ||
        ((name == "box-shadow" || name == "text-shadow") && lower_value == "none"))
      return std::nullopt;
    if (name == "color" || name == "background-color") {
      auto c = color(value, where);
      if (!c) return err(c.error());
      out.push_back({name == "color" ? Property::color : Property::background_color, *c});
      return std::nullopt;
    }
    if (name == "background-image" || name == "background") {
      if (name == "background" && !lower_value.starts_with("linear-gradient(") && lower_value != "none") {
        auto c = color(value, where);
        if (!c) return err(c.error());
        out.push_back({Property::background_color, *c});
        out.push_back({Property::background_image, std::optional<Gradient>{}});
        return std::nullopt;
      }
      auto g = image(value, where);
      if (!g) return err(g.error());
      out.push_back({Property::background_image, *g});
      return std::nullopt;
    }
    if (name == "border") return border(value, 0, 4, where, out);
    constexpr std::array<std::string_view, 4> side_names{"top", "right", "bottom", "left"};
    for (std::size_t i = 0; i < 4; ++i) {
      const std::string prefix = "border-" + std::string{side_names[i]};
      if (name == prefix) return border(value, i, 1, where, out);
      if (name == prefix + "-width") {
        auto w = length(value, where, false);
        if (!w) return err(w.error());
        out.push_back({side(Property::border_top_width, i), *w});
        return std::nullopt;
      }
      if (name == prefix + "-color") {
        auto c = color(value, where);
        if (!c) return err(c.error());
        out.push_back({side(Property::border_top_color, i), std::optional{*c}});
        return std::nullopt;
      }
    }
    const auto four = [&](Property top, bool is_color, bool negative_ok) -> std::optional<Diagnostic> {
      const auto s = sides(values);
      if (!s) return Diagnostic{where.line, where.column, name + " takes 1 to 4 values"};
      for (std::size_t i = 0; i < 4; ++i) {
        if (is_color) {
          auto c = color((*s)[i], where);
          if (!c) return c.error();
          out.push_back({side(top, i), std::optional{*c}});
        } else {
          auto l = length((*s)[i], where, negative_ok);
          if (!l) return l.error();
          out.push_back({side(top, i), *l});
        }
      }
      return std::nullopt;
    };
    if (name == "margin") return four(Property::margin_top, false, true);
    if (name == "padding") return four(Property::padding_top, false, false);
    if (name == "border-width") return four(Property::border_top_width, false, false);
    if (name == "border-color") return four(Property::border_top_color, true, false);
    constexpr std::array<std::pair<std::string_view, Property>, 9> single{{
        {"margin-top", Property::margin_top}, {"margin-right", Property::margin_right},
        {"margin-bottom", Property::margin_bottom}, {"margin-left", Property::margin_left},
        {"padding-top", Property::padding_top}, {"padding-right", Property::padding_right},
        {"padding-bottom", Property::padding_bottom}, {"padding-left", Property::padding_left},
        {"min-width", Property::min_width},
    }};
    for (const auto& [n, p] : single) {
      if (name != n) continue;
      auto l = length(value, where, name.starts_with("margin"));
      if (!l) return err(l.error());
      out.push_back({p, *l});
      return std::nullopt;
    }
    if (name == "border-radius") {
      if (values.size() != 1) return Diagnostic{where.line, where.column, "border-radius takes one value"};
      auto l = length(value, where, false);
      if (!l) return err(l.error());
      out.push_back({Property::border_radius, *l});
      return std::nullopt;
    }
    if (name == "font-size") {
      auto l = length(value, where, false);
      if (!l || *l == 0 || *l > 1000) return Diagnostic{where.line, where.column, "font-size: expected a size from 1px to 1000px"};
      out.push_back({Property::font_size, *l});
      return std::nullopt;
    }
    if (name == "font-weight") {
      std::int32_t w = 0;
      if (lower_value == "normal") w = 400;
      else if (lower_value == "bold") w = 700;
      else if (const auto n = json::parse(value); n && n->number() && n->number()->integer())
        w = static_cast<std::int32_t>(std::clamp<std::int64_t>(*n->number()->integer(), 0, 1001));
      if (w < 1 || w > 1000) return Diagnostic{where.line, where.column, "font-weight: expected normal, bold or 1 to 1000"};
      out.push_back({Property::font_weight, w});
      return std::nullopt;
    }
    if (name == "font-family") {
      std::vector<std::string> families;
      for (const auto f : detail::split(value, true)) {
        auto t = detail::trim(f);
        if (t.size() >= 2 && (t.front() == '\'' || t.front() == '"') && t.back() == t.front()) t = t.substr(1, t.size() - 2);
        if (!t.empty()) families.emplace_back(t);
      }
      if (families.empty()) return Diagnostic{where.line, where.column, "font-family: expected a family name"};
      out.push_back({Property::font_family, std::move(families)});
      return std::nullopt;
    }
    warnings_.push_back({where.line, where.column, name + " is not supported and is ignored"});
    return std::nullopt;
  }

  std::string_view s_;
  std::vector<Diagnostic>& warnings_;
  std::size_t at_ = 0, line_start_ = 0;
  std::uint32_t line_ = 1;
  std::uint32_t order_ = 0;
  std::vector<std::pair<std::string, Rgba>> colors_;
};

[[nodiscard]] constexpr std::expected<Stylesheet, Diagnostic> parse(std::string_view text,
                                                                    std::vector<Diagnostic>& warnings) {
  return Parser{text, warnings}.parse();
}

}  // namespace nbar::style
