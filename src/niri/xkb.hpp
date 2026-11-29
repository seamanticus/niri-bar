#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// xkb's layout registry (rules/evdev.xml), read as libxkbregistry reads it, for the names
// Waybar's language module shows. Only the elements naming layouts and variants are read.
namespace nbar::niri {

struct Layout {
  std::string description;  // what niri reports: "English (US)"
  std::string name;         // "us"
  std::string variant;      // "", or e.g. "intl"
  std::string brief;        // shortDescription, "en"; a variant without one takes its layout's
  friend constexpr bool operator==(const Layout&, const Layout&) = default;
};

namespace detail {

[[nodiscard]] constexpr std::string decode_entities(std::string_view s) {
  std::string out;
  constexpr std::pair<std::string_view, char> entities[] = {
      {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}};
  for (std::size_t i = 0; i < s.size();) {
    bool matched = false;
    if (s[i] == '&')
      for (const auto& [e, c] : entities)
        if (s.substr(i).starts_with(e)) {
          out.push_back(c), i += e.size(), matched = true;
          break;
        }
    if (!matched) out.push_back(s[i++]);
  }
  return out;
}

// At '<': where a comment, declaration or processing instruction ends (npos if unterminated),
// or nullopt for an element tag.
[[nodiscard]] constexpr std::optional<std::size_t> skip_special(std::string_view xml, std::size_t at) {
  constexpr std::pair<std::string_view, std::string_view> kinds[] = {{"<!--", "-->"}, {"<?", "?>"}, {"<!", ">"}};
  for (const auto& [open, close] : kinds) {
    if (!xml.substr(at).starts_with(open)) continue;
    const auto end = xml.find(close, at + open.size());
    return end == xml.npos ? xml.npos : end + close.size();
  }
  return std::nullopt;
}

}  // namespace detail

// Layouts and variants in registry order: each layout, then its variants. Malformed markup
// ends the scan with what was read so far.
[[nodiscard]] constexpr std::vector<Layout> parse_registry(std::string_view xml) {
  std::vector<Layout> out;
  std::vector<std::string> stack;  // open element names
  struct Item {
    std::string name, brief, description;
  } item;
  Layout layout;  // the enclosing layout, once its configItem has closed
  std::string text;
  std::size_t i = 0;
  while (i < xml.size()) {
    if (xml[i] != '<') {
      const auto lt = xml.find('<', i);
      text.append(xml.substr(i, lt - i));
      i = lt == xml.npos ? xml.size() : lt;
      continue;
    }
    // Comments, declarations and processing instructions carry nothing we read.
    if (const auto skipped = detail::skip_special(xml, i)) {
      if (*skipped == xml.npos) return out;
      i = *skipped;
      continue;
    }
    const auto gt = xml.find('>', i);
    if (gt == xml.npos) return out;
    std::string_view tag = xml.substr(i + 1, gt - i - 1);
    i = gt + 1;
    const bool closing = tag.starts_with('/');
    const bool empty = tag.ends_with('/');
    if (closing) tag.remove_prefix(1);
    if (empty) tag.remove_suffix(1);
    const auto name = tag.substr(0, tag.find_first_of(" \t\r\n"));
    if (!closing) {
      stack.emplace_back(name);
      text.clear();
      if (name == "configItem") item = {};
      if (!empty) continue;
    }
    if (stack.empty() || stack.back() != name) return out;
    stack.pop_back();
    const std::string parent = stack.empty() ? "" : stack.back();
    const std::string grandparent = stack.size() >= 2 ? stack[stack.size() - 2] : "";
    if (parent == "configItem" && (grandparent == "layout" || grandparent == "variant")) {
      // Only the configItem's own name/description, not those of nested lists.
      if (name == "name") item.name = detail::decode_entities(text);
      else if (name == "shortDescription") item.brief = detail::decode_entities(text);
      else if (name == "description") item.description = detail::decode_entities(text);
    } else if (name == "configItem" && parent == "layout") {
      layout = {item.description, item.name, "", item.brief};
      out.push_back(layout);
    } else if (name == "configItem" && parent == "variant") {
      out.push_back({item.description, layout.name, item.name, item.brief.empty() ? layout.brief : item.brief});
    }
    text.clear();
  }
  return out;
}

// The first entry with this description, as rxkb_layout_first/next finds it.
[[nodiscard]] constexpr std::optional<Layout> find_layout(const std::vector<Layout>& registry,
                                                          std::string_view description) {
  for (const auto& l : registry)
    if (l.description == description) return l;
  return std::nullopt;
}

}  // namespace nbar::niri
