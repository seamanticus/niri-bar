#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "config/bar.hpp"
#include "config/json.hpp"
#include "config/map.hpp"
#include "format.hpp"
#include "text/markup.hpp"

// The modules this build draws, their config sections, and the pure part of what they do.
namespace nbar::modules {

// Keys every label module accepts, inherited by each module's config. Tooltip keys are read
// now so that a config using them does not warn; they take effect with tooltips.
struct LabelKeys {
  std::optional<std::string> format;
  json::Value format_icons;
  std::optional<std::int32_t> min_length, max_length;
  json::Value tooltip, tooltip_format;
  std::optional<std::string> on_click, on_click_right, on_click_middle, on_click_forward, on_click_backward,
      on_scroll_up, on_scroll_down, on_scroll_left, on_scroll_right;
};

struct ClockConfig : LabelKeys {
  json::Value calendar, actions;
};

enum class ReturnType : std::uint8_t { plain, json };

struct CustomConfig : LabelKeys {
  std::optional<std::string> exec;
  std::optional<std::int32_t> interval;  // seconds; unset with exec: the command runs continuously
  std::optional<std::int32_t> signal;    // SIGRTMIN + signal runs exec again
  std::optional<ReturnType> return_type;
  bool exec_on_event = true;  // a click or scroll that ran a command also reruns exec
};

struct GroupConfig {
  std::vector<std::string> modules;
  std::optional<std::string> orientation;
};

// A module's name split the Waybar way: "custom/crypto#a" is kind custom, CSS id
// custom-crypto, CSS class a.
struct Name {
  std::string kind;  // clock, custom, group, niri/workspaces, ...
  std::string id;
  std::string css_class;
  friend constexpr bool operator==(const Name&, const Name&) = default;
};

[[nodiscard]] constexpr Name split_name(std::string_view full) {
  const auto hash = full.find('#');
  const std::string_view base = full.substr(0, hash);
  Name n;
  n.css_class = hash == full.npos ? "" : std::string{full.substr(hash + 1)};
  const auto slash = base.find('/');
  if (base.starts_with("custom/")) n.kind = "custom", n.id = "custom-" + std::string{base.substr(7)};
  else if (base.starts_with("group/")) n.kind = "group", n.id = std::string{base.substr(6)};
  else n.kind = std::string{base}, n.id = slash == base.npos ? std::string{base} : std::string{base.substr(slash + 1)};
  return n;
}

// What a script printed: Waybar's text, tooltip, class list, alt and percentage.
struct Output {
  std::string text, tooltip, alt;
  std::vector<std::string> classes;
  std::int32_t percentage = 0;
  friend constexpr bool operator==(const Output&, const Output&) = default;
};

// return-type json: one object per line; the last well-formed line wins. nullopt when no
// line is an object.
[[nodiscard]] constexpr std::optional<Output> parse_json_output(std::string_view out) {
  std::optional<Output> last;
  while (!out.empty()) {
    const auto nl = out.find('\n');
    const auto line = out.substr(0, nl);
    out = nl == out.npos ? std::string_view{} : out.substr(nl + 1);
    const auto v = json::parse(line);
    if (!v || !v->object()) continue;
    Output o;
    const auto str = [&](std::string_view key) {
      const auto* x = v->find(key);
      return x && x->string() ? *x->string() : std::string{};
    };
    o.text = str("text"), o.tooltip = str("tooltip"), o.alt = str("alt");
    if (const auto* c = v->find("class")) {
      if (c->string()) o.classes.push_back(*c->string());
      else if (c->array())
        for (const auto& item : *c->array())
          if (item.string()) o.classes.push_back(*item.string());
    }
    if (const auto* p = v->find("percentage"); p && p->number()) {
      const auto r = p->number()->scaled(0).value_or(0);
      o.percentage = static_cast<std::int32_t>(std::clamp<std::int64_t>(r, -1'000'000, 1'000'000));
    }
    std::erase(o.classes, std::string{});
    last = std::move(o);
  }
  return last;
}

// Plain output: line 1 is the text (and the tooltip unless line 2 gives one), line 3 a class.
[[nodiscard]] constexpr Output parse_plain_output(std::string_view out) {
  Output o;
  for (int i = 0; i < 3 && !out.empty(); ++i) {
    const auto nl = out.find('\n');
    const std::string line{out.substr(0, nl)};
    out = nl == out.npos ? std::string_view{} : out.substr(nl + 1);
    if (i == 0) o.text = o.tooltip = line;
    else if (i == 1) o.tooltip = line;
    else if (!line.empty()) o.classes.push_back(line);
  }
  return o;
}

// Splits a stream into lines as bytes arrive. A line longer than the cap is dropped whole,
// so a runaway script cannot grow memory without bound.
class LineBuffer {
 public:
  static constexpr std::size_t default_max_line = 64 * 1024;
  constexpr explicit LineBuffer(std::size_t max_line = default_max_line) : max_line_{max_line} {}

  // Complete lines in data, without their '\n'.
  [[nodiscard]] constexpr std::vector<std::string> feed(std::string_view data) {
    std::vector<std::string> lines;
    for (const char c : data) {
      if (c == '\n') {
        if (!overflow_) lines.push_back(std::move(partial_));
        partial_.clear();
        overflow_ = false;
      } else if (partial_.size() < max_line_) {
        partial_.push_back(c);
      } else {
        overflow_ = true;
        partial_.clear();
      }
    }
    return lines;
  }

 private:
  std::size_t max_line_;
  std::string partial_;
  bool overflow_ = false;
};

// A label's text after its format and length limits. Empty text hides the module.
[[nodiscard]] constexpr std::string limit(std::string text, std::optional<std::int32_t> max_length) {
  if (!max_length || *max_length <= 0 || format::code_points(text) <= std::size_t(*max_length)) return text;
  std::string out;
  std::size_t kept = 0;
  for (const char c : text) {
    if ((static_cast<unsigned char>(c) & 0xC0) != 0x80 && kept++ == std::size_t(*max_length - 1)) break;
    out.push_back(c);
  }
  return out + "\u2026";  // Pango's ellipsis at the end
}

// Waybar's getIcon: an object is first narrowed to its entry for the first alt that has one
// (a string or an array), else to "default". An array of strings is indexed by
// percentage in steps of (max, or 100) / size; an array of {"icon", "max"} objects gives the
// first icon whose max is at least the percentage, else the last. Else no icon.
[[nodiscard]] constexpr std::string icon(const json::Value& icons, std::int32_t percentage,
                                         const std::vector<std::string>& alts, std::int32_t max = 0) {
  const json::Value* v = &icons;
  if (icons.object()) {
    v = nullptr;
    for (const auto& alt : alts)
      if (const auto* a = alt.empty() ? nullptr : icons.find(alt); a && (a->string() || a->array())) {
        v = a;
        break;
      }
    if (!v) v = icons.find("default");
    if (!v) return {};
  }
  if (const auto* a = v->array(); a && !a->empty()) {
    if (a->front().object()) {
      std::string last;
      for (const auto& t : *a) {
        const auto* ic = t.find("icon");
        const auto* m = t.find("max");
        const auto limit = m && m->number() ? m->number()->integer() : std::nullopt;
        if (!ic || !ic->string() || !limit || *limit < 0) continue;
        last = *ic->string();
        if (percentage <= *limit) return last;
      }
      return last;
    }
    const auto n = static_cast<std::int32_t>(a->size());
    const std::int32_t step = std::max(1, (max == 0 ? 100 : max) / n);
    const auto i = static_cast<std::size_t>(std::clamp(percentage / step, 0, n - 1));
    return (*a)[i].string() ? *(*a)[i].string() : std::string{};
  }
  return v->string() ? *v->string() : std::string{};
}

// Waybar labels take Pango markup. Until markup is drawn, tags are dropped and the five
// standard entities decoded, so a script's <span> shows as its text rather than as tags.
[[nodiscard]] constexpr std::string markup_to_text(std::string_view m) {
  std::string out;
  constexpr std::pair<std::string_view, char> entities[] = {
      {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}};
  for (std::size_t i = 0; i < m.size();) {
    if (m[i] == '<') {
      const auto close = m.find('>', i);
      if (close == m.npos) break;  // an unterminated tag: drop the rest, as Pango rejects it
      i = close + 1;
      continue;
    }
    if (m[i] == '&') {
      bool matched = false;
      for (const auto& [e, c] : entities)
        if (m.substr(i).starts_with(e)) {
          out.push_back(c);
          i += e.size();
          matched = true;
          break;
        }
      if (matched) continue;
    }
    out.push_back(m[i++]);
  }
  return out;
}

// limit() on runs: the visible text cut to max_length code points, the ellipsis in the
// attributes of the run it follows.
[[nodiscard]] constexpr std::vector<markup::Run> limit_runs(std::vector<markup::Run> runs,
                                                            std::optional<std::int32_t> max_length) {
  std::size_t total = 0;
  for (const auto& r : runs) total += format::code_points(r.text);
  if (!max_length || *max_length <= 0 || total <= std::size_t(*max_length)) return runs;
  std::size_t keep = std::size_t(*max_length) - 1;
  std::vector<markup::Run> out;
  for (auto& r : runs) {
    if (keep == 0) break;
    std::string cut;
    for (const char c : r.text) {
      if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) {
        if (keep == 0) break;
        --keep;
      }
      cut.push_back(c);
    }
    // A code point's continuation bytes follow it.
    out.push_back({std::move(cut), r.attrs});
  }
  const auto attrs = out.empty() ? markup::Attrs{} : out.back().attrs;
  out.push_back({"\u2026", attrs});
  return out;
}

// Does a strftime spec show seconds, so the clock must tick every second?
[[nodiscard]] constexpr bool shows_seconds(std::string_view spec) {
  for (std::size_t i = 0; i + 1 < spec.size(); ++i) {
    if (spec[i] != '%') continue;
    std::size_t k = i + 1;
    while (k < spec.size() && (spec[k] == 'E' || spec[k] == 'O' || spec[k] == '-' || spec[k] == '_' || spec[k] == '0')) ++k;
    if (k < spec.size() && std::string_view{"STrscX+"}.contains(spec[k])) return true;
    i = k;
  }
  return false;
}

}  // namespace nbar::modules
