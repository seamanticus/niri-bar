#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "paint.hpp"

// Pango markup, the subset Waybar configs and scripts use: <span> with colour, background,
// alpha, size, weight, style, family / font, underline, strikethrough and text_transform;
// <b> <i> <u> <s> <big> <small> <tt> <sub> <sup>; the XML entities. Parsed into runs of text
// with their attributes; sizes stay relative until a run is drawn at a label's font size.
namespace nbar::markup {

using paint::Rgba;

enum class Transform : std::uint8_t { none, upper, lower, capitalize };

// A size: an absolute one (1/64 px) if any span set one, scaled by every relative size
// below it (per mille). Absent both, the label's own size.
struct Size {
  std::optional<std::int32_t> abs64;
  std::int32_t scale_pm = 1000;
  friend constexpr bool operator==(const Size&, const Size&) = default;

  // At most max_px: relative sizes multiply without bound, and a glyph's bitmap grows with the square.
  static constexpr std::int32_t max_px = 1000;
  [[nodiscard]] constexpr std::int32_t px(std::int32_t base_px) const {
    const std::int64_t abs = abs64 ? *abs64 : std::int64_t{base_px} * 64;
    return static_cast<std::int32_t>(std::clamp<std::int64_t>((abs * scale_pm + 32'000) / 64'000, 1, max_px));
  }
};

struct Attrs {
  std::optional<Rgba> fg, bg;
  std::optional<std::uint8_t> fg_alpha, bg_alpha;
  std::optional<std::int32_t> weight;
  std::optional<bool> italic;
  bool underline = false, strike = false;
  Size size;
  std::optional<std::vector<std::string>> family;
  Transform transform = Transform::none;
  friend constexpr bool operator==(const Attrs&, const Attrs&) = default;
};

struct Run {
  std::string text;
  Attrs attrs;
  friend constexpr bool operator==(const Run&, const Run&) = default;
};

// Text put into markup: & < > " ' become entities, as Waybar's sanitize_string does.
[[nodiscard]] constexpr std::string escape(std::string_view s) {
  std::string out;
  for (const char c : s) {
    switch (c) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      case '\'': out += "&apos;"; break;
      default: out.push_back(c);
    }
  }
  return out;
}

[[nodiscard]] constexpr std::string plain(const std::vector<Run>& runs) {
  std::string s;
  for (const auto& r : runs) s += r.text;
  return s;
}

namespace detail {

[[nodiscard]] constexpr std::string lower(std::string_view s) {
  std::string out{s};
  for (auto& c : out)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return out;
}

[[nodiscard]] constexpr int hex(char c) {
  return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

// Pango colours: #rgb, #rrggbb, #rrrgggbbb, #rrrrggggbbbb (the high byte kept), #rrggbbaa,
// and the common names. Pango knows all X11 names; these are the ones configs use.
[[nodiscard]] constexpr std::optional<Rgba> colour(std::string_view v) {
  if (v.starts_with('#')) {
    const auto h = v.substr(1);
    const auto ok = std::ranges::all_of(h, [](char c) { return hex(c) >= 0; });
    if (!ok) return std::nullopt;
    const auto byte = [&](std::size_t at, std::size_t digits) {
      // The first two digits are the high byte; one digit is doubled (#abc is #aabbcc).
      const int hi = hex(h[at]), lo = digits == 1 ? hi : hex(h[at + 1]);
      return static_cast<std::uint8_t>(hi * 16 + lo);
    };
    switch (h.size()) {
      case 3: return Rgba{byte(0, 1), byte(1, 1), byte(2, 1), 255};
      case 6: return Rgba{byte(0, 2), byte(2, 2), byte(4, 2), 255};
      case 8: return Rgba{byte(0, 2), byte(2, 2), byte(4, 2), byte(6, 2)};
      case 9: return Rgba{byte(0, 2), byte(3, 2), byte(6, 2), 255};
      case 12: return Rgba{byte(0, 2), byte(4, 2), byte(8, 2), 255};
      default: return std::nullopt;
    }
  }
  constexpr std::pair<std::string_view, Rgba> names[] = {
      {"black", {0, 0, 0, 255}},         {"white", {255, 255, 255, 255}},   {"red", {255, 0, 0, 255}},
      {"green", {0, 255, 0, 255}},       {"blue", {0, 0, 255, 255}},        {"yellow", {255, 255, 0, 255}},
      {"cyan", {0, 255, 255, 255}},      {"magenta", {255, 0, 255, 255}},   {"orange", {255, 165, 0, 255}},
      {"gray", {190, 190, 190, 255}},    {"grey", {190, 190, 190, 255}},    {"purple", {160, 32, 240, 255}},
      {"pink", {255, 192, 203, 255}},    {"brown", {165, 42, 42, 255}},     {"transparent", {0, 0, 0, 0}}};
  const auto n = lower(v);
  for (const auto& [name, c] : names)
    if (n == name) return c;
  return std::nullopt;
}

// A number with up to three decimals, as thousandths; nullopt if anything follows it.
[[nodiscard]] constexpr std::optional<std::int64_t> milli(std::string_view v) {
  if (v.empty()) return std::nullopt;
  std::int64_t whole = 0, frac = 0;
  std::size_t i = 0;
  for (; i < v.size() && v[i] >= '0' && v[i] <= '9'; ++i) {
    whole = whole * 10 + (v[i] - '0');
    if (whole > 1'000'000) return std::nullopt;
  }
  int digits = 0;
  if (i < v.size() && v[i] == '.')
    for (++i; i < v.size() && v[i] >= '0' && v[i] <= '9'; ++i)
      if (digits < 3) frac = frac * 10 + (v[i] - '0'), ++digits;
  if (i != v.size()) return std::nullopt;
  while (digits < 3) frac *= 10, ++digits;
  return whole * 1000 + frac;
}

// Pango's size: 1024ths of a point, "<n>pt", "<n>px", "<n>%", the absolute keywords (scales of
// the default size) and smaller / larger (a factor of 1.2). Points are 96 dpi, as GTK draws.
[[nodiscard]] constexpr bool apply_size(Size& s, std::string_view v) {
  constexpr std::pair<std::string_view, std::int32_t> keywords[] = {
      {"xx-small", 579}, {"x-small", 694}, {"small", 833}, {"medium", 1000},
      {"large", 1200},   {"x-large", 1440}, {"xx-large", 1728}};
  for (const auto& [k, pm] : keywords)
    if (v == k) return s = Size{std::nullopt, pm}, true;
  // Nested relative sizes stay within 1/1000x..1000x, so the per-mille scale never overflows.
  const auto rescale = [&](std::int64_t pm) {
    s.scale_pm = static_cast<std::int32_t>(std::clamp<std::int64_t>(pm, 1, 1'000'000));
    return true;
  };
  if (v == "smaller") return rescale(std::int64_t{s.scale_pm} * 1000 / 1200);
  if (v == "larger") return rescale(std::int64_t{s.scale_pm} * 1200 / 1000);
  const auto set_px64 = [&](std::int64_t px64) {
    if (px64 <= 0 || px64 > 64 * 1000) return false;
    s = Size{static_cast<std::int32_t>(px64), 1000};
    return true;
  };
  if (v.ends_with("pt")) {
    const auto m = milli(v.substr(0, v.size() - 2));
    return m && set_px64(*m * 64 * 4 / 3 / 1000);
  }
  if (v.ends_with("px")) {
    const auto m = milli(v.substr(0, v.size() - 2));
    return m && set_px64(*m * 64 / 1000);
  }
  if (v.ends_with('%')) {
    const auto m = milli(v.substr(0, v.size() - 1));
    if (!m || *m == 0 || *m > 1'000'000) return false;
    s.scale_pm = static_cast<std::int32_t>(std::clamp<std::int64_t>(std::int64_t{s.scale_pm} * *m / 100'000, 1, 1'000'000));
    return true;
  }
  const auto m = milli(v);
  return m && set_px64(*m / 1000 * 64 * 4 / 3 / 1024);  // 1024ths of a point
}

[[nodiscard]] constexpr std::optional<std::int32_t> weight_of(std::string_view v) {
  constexpr std::pair<std::string_view, std::int32_t> names[] = {
      {"thin", 100},   {"ultralight", 200}, {"light", 300},   {"semilight", 350}, {"book", 380},
      {"normal", 400}, {"medium", 500},     {"semibold", 600}, {"bold", 700},     {"ultrabold", 800},
      {"heavy", 900},  {"ultraheavy", 1000}};
  const auto n = lower(v);
  for (const auto& [name, w] : names)
    if (n == name) return w;
  const auto m = milli(v);
  if (!m || *m % 1000 || *m < 100'000 || *m > 1'000'000) return std::nullopt;
  return static_cast<std::int32_t>(*m / 1000);
}

// Pango's alpha: 1..65535, or a percentage. Returned as 0..255.
[[nodiscard]] constexpr std::optional<std::uint8_t> alpha_of(std::string_view v) {
  if (v.ends_with('%')) {
    const auto m = milli(v.substr(0, v.size() - 1));
    if (!m || *m > 100'000) return std::nullopt;
    return static_cast<std::uint8_t>((*m * 255 + 50'000) / 100'000);
  }
  const auto m = milli(v);
  if (!m || *m % 1000 || *m < 1000 || *m > 65'535'000) return std::nullopt;
  return static_cast<std::uint8_t>((*m / 1000 * 255 + 32767) / 65535);
}

// A Pango font description: "[families] [style words] [size]", e.g.
// "JetBrainsMono Nerd Font Bold 11". Words are read from the end while they are styles.
[[nodiscard]] constexpr bool apply_font(Attrs& a, std::string_view desc) {
  std::vector<std::string_view> words;
  for (std::size_t i = 0; i < desc.size();) {
    while (i < desc.size() && desc[i] == ' ') ++i;
    const auto start = i;
    while (i < desc.size() && desc[i] != ' ') ++i;
    if (i > start) words.push_back(desc.substr(start, i - start));
  }
  constexpr std::string_view styles[] = {"normal", "roman", "italic", "oblique"};
  while (!words.empty()) {
    const auto w = words.back();
    const auto lw = lower(w);
    if (const auto px = w.ends_with("px") ? milli(w.substr(0, w.size() - 2)) : std::nullopt; px) {
      a.size = Size{static_cast<std::int32_t>(*px * 64 / 1000), 1000};
    } else if (const auto pt = milli(w); pt) {
      a.size = Size{static_cast<std::int32_t>(*pt * 64 * 4 / 3 / 1000), 1000};
    } else if (const auto wt = weight_of(lw); wt && lw.find_first_of("0123456789") == std::string::npos) {
      a.weight = *wt;
    } else if (std::ranges::find(styles, std::string_view{lw}) != std::end(styles)) {
      a.italic = lw == "italic" || lw == "oblique";
    } else {
      break;
    }
    words.pop_back();
  }
  if (words.empty()) return true;
  std::string families;
  for (std::size_t i = 0; i < words.size(); ++i) families += (i ? " " : "") + std::string{words[i]};
  std::vector<std::string> list;
  for (std::size_t i = 0; i <= families.size();) {
    const auto comma = families.find(',', i);
    auto f = std::string_view{families}.substr(i, comma == std::string::npos ? std::string::npos : comma - i);
    while (!f.empty() && f.front() == ' ') f.remove_prefix(1);
    while (!f.empty() && f.back() == ' ') f.remove_suffix(1);
    if (!f.empty()) list.emplace_back(f);
    if (comma == std::string::npos) break;
    i = comma + 1;
  }
  if (!list.empty()) a.family = std::move(list);
  return true;
}

[[nodiscard]] constexpr bool apply_attribute(Attrs& a, std::string_view name, std::string_view v) {
  if (name == "color" || name == "foreground" || name == "fgcolor") {
    const auto c = colour(v);
    return c && (a.fg = *c, true);
  }
  if (name == "background" || name == "bgcolor") {
    const auto c = colour(v);
    return c && (a.bg = *c, true);
  }
  if (name == "alpha" || name == "fgalpha") {
    const auto x = alpha_of(v);
    return x && (a.fg_alpha = *x, true);
  }
  if (name == "bgalpha") {
    const auto x = alpha_of(v);
    return x && (a.bg_alpha = *x, true);
  }
  if (name == "size" || name == "font_size") return apply_size(a.size, v);
  if (name == "weight" || name == "font_weight") {
    const auto w = weight_of(v);
    return w && (a.weight = *w, true);
  }
  if (name == "style" || name == "font_style") {
    const auto l = lower(v);
    if (l != "normal" && l != "italic" && l != "oblique") return false;
    a.italic = l != "normal";
    return true;
  }
  if (name == "face" || name == "font_family") {
    if (v.empty()) return false;
    a.family = std::vector<std::string>{std::string{v}};
    return true;
  }
  if (name == "font" || name == "font_desc") return apply_font(a, v);
  if (name == "underline") {
    const auto l = lower(v);
    if (l != "none" && l != "single" && l != "double" && l != "low" && l != "error") return false;
    a.underline = l != "none";
    return true;
  }
  if (name == "strikethrough") {
    if (v != "true" && v != "false") return false;
    a.strike = v == "true";
    return true;
  }
  if (name == "text_transform") {
    const auto l = lower(v);
    if (l == "none") a.transform = Transform::none;
    else if (l == "uppercase") a.transform = Transform::upper;
    else if (l == "lowercase") a.transform = Transform::lower;
    else if (l == "capitalize") a.transform = Transform::capitalize;
    else return false;
    return true;
  }
  // Attributes Pango has and the bar does not draw: accepted, so the text still shows.
  constexpr std::string_view ignored[] = {"stretch", "font_stretch", "variant", "font_variant", "rise", "baseline_shift",
                                          "letter_spacing", "lang", "fallback", "gravity", "gravity_hint",
                                          "underline_color", "strikethrough_color", "font_features", "insert_hyphens",
                                          "allow_breaks", "show", "line_height", "segment", "overline", "overline_color",
                                          "font_scale"};
  return std::ranges::find(ignored, name) != std::end(ignored);
}

// ASCII case changes; other letters are kept (the bar has no Unicode case tables).
constexpr void transform(std::string& s, Transform t, bool& word_start) {
  for (auto& c : s) {
    const bool upper = c >= 'A' && c <= 'Z', lw = c >= 'a' && c <= 'z';
    if (t == Transform::upper && lw) c = static_cast<char>(c - 'a' + 'A');
    else if (t == Transform::lower && upper) c = static_cast<char>(c - 'A' + 'a');
    else if (t == Transform::capitalize && word_start && lw) c = static_cast<char>(c - 'a' + 'A');
    word_start = c == ' ' || c == '\t' || c == '\n';
  }
}

constexpr void put_utf8(std::string& out, char32_t c) {
  const auto b = [&](std::uint32_t x) { out.push_back(static_cast<char>(x)); };
  if (c < 0x80) b(c);
  else if (c < 0x800) b(0xC0 | c >> 6), b(0x80 | (c & 0x3F));
  else if (c < 0x10000) b(0xE0 | c >> 12), b(0x80 | (c >> 6 & 0x3F)), b(0x80 | (c & 0x3F));
  else b(0xF0 | c >> 18), b(0x80 | (c >> 12 & 0x3F)), b(0x80 | (c >> 6 & 0x3F)), b(0x80 | (c & 0x3F));
}

// &name; or &#n; / &#xh; at s[i] (which is '&'): the text and its length, or nullopt.
[[nodiscard]] constexpr std::optional<std::pair<std::string, std::size_t>> entity(std::string_view s, std::size_t i) {
  const auto semi = s.find(';', i);
  if (semi == std::string_view::npos || semi - i > 10) return std::nullopt;
  const auto body = s.substr(i + 1, semi - i - 1);
  constexpr std::pair<std::string_view, char> named[] = {{"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''}};
  for (const auto& [n, c] : named)
    if (body == n) return std::pair{std::string(1, c), semi - i + 1};
  if (body.size() < 2 || body[0] != '#') return std::nullopt;
  const bool is_hex = body[1] == 'x' || body[1] == 'X';
  std::uint32_t v = 0;
  for (const char c : body.substr(is_hex ? 2 : 1)) {
    const int d = is_hex ? hex(c) : (c >= '0' && c <= '9' ? c - '0' : -1);
    if (d < 0 || v > 0x10FFFF) return std::nullopt;
    v = v * (is_hex ? 16 : 10) + static_cast<std::uint32_t>(d);
  }
  if (v == 0 || v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF)) return std::nullopt;
  std::string out;
  put_utf8(out, v);
  return std::pair{std::move(out), semi - i + 1};
}

}  // namespace detail

// The runs of a markup string, merging neighbours with the same attributes; nullopt for
// malformed markup (an unknown tag or attribute, a bad value, unbalanced tags, a stray &).
[[nodiscard]] constexpr std::optional<std::vector<Run>> parse(std::string_view m) {
  std::vector<Run> out;
  std::vector<std::pair<std::string, Attrs>> stack;  // open tag and the attributes inside it
  Attrs current;
  bool word_start = true;
  const auto emit = [&](std::string text) {
    detail::transform(text, current.transform, word_start);
    if (text.empty()) return;
    if (!out.empty() && out.back().attrs == current) out.back().text += text;
    else out.push_back({std::move(text), current});
  };
  std::string pending;
  for (std::size_t i = 0; i < m.size();) {
    const char c = m[i];
    if (c == '&') {
      const auto e = detail::entity(m, i);
      if (!e) return std::nullopt;
      pending += e->first;
      i += e->second;
      continue;
    }
    if (c != '<') {
      pending.push_back(c);
      ++i;
      continue;
    }
    const auto close = m.find('>', i);
    if (close == std::string_view::npos) return std::nullopt;
    emit(std::exchange(pending, {}));
    std::string_view tag = m.substr(i + 1, close - i - 1);
    i = close + 1;
    if (tag.starts_with('/')) {
      if (stack.empty() || stack.back().first != tag.substr(1)) return std::nullopt;
      current = stack.back().second;
      stack.pop_back();
      continue;
    }
    const auto sp = tag.find_first_of(" \t\n");
    const std::string name{tag.substr(0, sp)};
    stack.emplace_back(name, current);
    if (name == "b") current.weight = 700;
    else if (name == "i") current.italic = true;
    else if (name == "u") current.underline = true;
    else if (name == "s") current.strike = true;
    else if (name == "big") (void)detail::apply_size(current.size, "larger");
    else if (name == "small" || name == "sub" || name == "sup") (void)detail::apply_size(current.size, "smaller");
    else if (name == "tt") current.family = std::vector<std::string>{"monospace"};
    else if (name != "span") return std::nullopt;
    if (sp == std::string_view::npos) continue;
    if (name != "span") {
      // Only span takes attributes.
      auto rest = tag.substr(sp);
      while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t' || rest.front() == '\n')) rest.remove_prefix(1);
      if (!rest.empty()) return std::nullopt;
      continue;
    }
    // name="value" or name='value', separated by whitespace.
    auto rest = tag.substr(sp);
    while (true) {
      while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t' || rest.front() == '\n')) rest.remove_prefix(1);
      if (rest.empty()) break;
      const auto eq = rest.find('=');
      if (eq == std::string_view::npos || eq + 1 >= rest.size()) return std::nullopt;
      auto attr = rest.substr(0, eq);
      while (!attr.empty() && attr.back() == ' ') attr.remove_suffix(1);
      const char q = rest[eq + 1];
      if (q != '"' && q != '\'') return std::nullopt;
      const auto end = rest.find(q, eq + 2);
      if (end == std::string_view::npos) return std::nullopt;
      std::string value;
      const auto raw = rest.substr(eq + 2, end - eq - 2);
      for (std::size_t k = 0; k < raw.size();) {
        if (raw[k] == '&') {
          const auto e = detail::entity(raw, k);
          if (!e) return std::nullopt;
          value += e->first;
          k += e->second;
        } else {
          value.push_back(raw[k++]);
        }
      }
      if (!detail::apply_attribute(current, attr, value)) return std::nullopt;
      rest = rest.substr(end + 1);
    }
  }
  if (!stack.empty()) return std::nullopt;
  emit(std::move(pending));
  return out;
}

// Runs for a label: its markup, or, if that does not parse, the text with its tags dropped
// in one plain run (GTK would show nothing; showing the text is kinder and still deterministic).
[[nodiscard]] constexpr std::vector<Run> runs_or_plain(std::string_view m, std::string fallback_text) {
  if (auto r = parse(m)) return std::move(*r);
  if (fallback_text.empty()) return {};
  return {Run{std::move(fallback_text), {}}};
}

}  // namespace nbar::markup
