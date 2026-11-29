#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "style/css.hpp"
#include "text/markup.hpp"

// The bar's widget tree and Waybar's box model: a widget's outer width is margin + border +
// padding + content, where content is at least min-width. The three sections sit left,
// centred and right; with fixed-center the centre is centred on the bar, else in the gap.
namespace nbar::layout {

// One widget: CSS identity, its text (labels only) or children (boxes), then the computed
// style and geometry, which layout() fills in.
struct Widget {
  std::string element;  // window, box, label, button
  std::string id;
  std::vector<std::string> classes;
  std::string text;                 // a label's visible text
  std::vector<markup::Run> runs;    // and its styled runs; empty runs with text: one plain run
  std::vector<Widget> children;
  bool hidden = false;  // a label with empty text, a box whose children are all hidden
  std::optional<std::size_t> module;  // the module this widget draws, for clicks
  std::optional<std::uint64_t> workspace;  // a niri workspace button: the workspace a click focuses
  bool hover = false;  // under the pointer, or holding the widget that is: matches :hover

  style::Style style;
  std::int32_t x = 0, width = 0;  // outer box, bar-relative logical pixels
  std::int32_t text_width = 0;    // measured by the caller before layout()
  friend constexpr bool operator==(const Widget&, const Widget&) = default;
};

[[nodiscard]] constexpr style::Node node_of(const Widget& w) {
  style::Node n{w.element, w.id, {}, w.hover};
  for (const auto& c : w.classes) n.classes.push_back(c);
  return n;
}

// What the pointer is on, identified so it can be found again in a newly built tree.
struct Hovered {
  std::size_t module;
  std::optional<std::uint64_t> workspace;
  friend constexpr bool operator==(const Hovered&, const Hovered&) = default;
};

// Sets hover on the innermost widget drawing h and on each widget around it, as GTK's :hover
// holds for a widget and its ancestors. Returns whether h was found under w.
constexpr bool mark_hover(Widget& w, const Hovered& h) {
  for (auto& c : w.children)
    if (mark_hover(c, h)) return w.hover = true;
  if (w.module == h.module && w.workspace == h.workspace) return w.hover = true;
  return false;
}

// Computes every widget's style from the root down.
constexpr void cascade(const style::Stylesheet& sheet, Widget& w, std::vector<style::Node>& path) {
  path.push_back(node_of(w));
  w.style = sheet.computed(path);
  for (auto& c : w.children) cascade(sheet, c, path);
  path.pop_back();
}

[[nodiscard]] constexpr std::int32_t horizontal_chrome(const style::Style& s) {
  return s.margin.left + s.margin.right + s.border_width.left + s.border_width.right + s.padding.left +
         s.padding.right;
}

// A box's children are separated by `spacing`, which applies only between visible children.
constexpr std::int32_t measure(Widget& w, std::int32_t spacing) {
  if (w.element == "label") {
    w.hidden = w.text.empty();
  } else {
    std::int32_t content = 0, shown = 0;
    for (auto& c : w.children) {
      const auto cw = measure(c, 0);
      if (c.hidden) continue;
      content += cw + (shown++ ? spacing : 0);
    }
    w.hidden = !w.children.empty() && shown == 0;
    w.text_width = content;
  }
  if (w.hidden) return w.width = 0;
  return w.width = horizontal_chrome(w.style) + std::max(w.text_width, w.style.min_width);
}

// Places w at x and its children inside its content box, left to right.
constexpr void place(Widget& w, std::int32_t x, std::int32_t spacing) {
  w.x = x;
  if (w.hidden) return;
  const auto& s = w.style;
  std::int32_t inner = x + s.margin.left + s.border_width.left + s.padding.left;
  // Content narrower than min-width is centred, as GTK centres a label in its allocation.
  inner += (std::max(w.text_width, s.min_width) - w.text_width) / 2;
  bool first = true;
  for (auto& c : w.children) {
    if (c.hidden) continue;
    if (!first) inner += spacing;
    place(c, inner, 0);
    inner += c.width;
    first = false;
  }
}

// root is window#niri-bar holding box#modules-left, -center, -right in that order; spacing
// is the bar's "spacing", between modules of a section.
constexpr void layout(Widget& root, std::int32_t bar_width, std::int32_t spacing, bool fixed_center) {
  for (auto& section : root.children) {
    measure(section, spacing);
    section.hidden = false;  // an empty section still holds its place, at zero width
  }
  const auto& s = root.style;
  const std::int32_t left_edge = s.margin.left + s.border_width.left + s.padding.left;
  const std::int32_t right_edge = bar_width - (s.margin.right + s.border_width.right + s.padding.right);
  root.x = 0, root.width = bar_width;
  if (root.children.size() != 3) return;
  auto& left = root.children[0];
  auto& center = root.children[1];
  auto& right = root.children[2];
  place(left, left_edge, spacing);
  place(right, right_edge - right.width, spacing);
  const std::int32_t gap_start = left_edge + left.width, gap_end = right_edge - right.width;
  std::int32_t cx = fixed_center ? (bar_width - center.width) / 2 : gap_start + (gap_end - gap_start - center.width) / 2;
  // Never overlap a neighbour: GTK pushes the centre widget aside when it would.
  cx = std::clamp(cx, gap_start, std::max(gap_start, gap_end - center.width));
  place(center, cx, spacing);
}

// The innermost visible widget under x that belongs to a module (margins excluded, as GTK's
// event box is the border box); nullptr over gaps between modules or empty bar.
[[nodiscard]] constexpr const Widget* hit_widget(const Widget& w, std::int32_t x) {
  if (w.hidden) return nullptr;
  if (w.element != "window" && (x < w.x + w.style.margin.left || x >= w.x + w.width - w.style.margin.right))
    return nullptr;
  for (const auto& c : w.children)
    if (const auto* hit = hit_widget(c, x)) return hit;
  return w.module ? &w : nullptr;
}

[[nodiscard]] constexpr std::optional<std::size_t> hit(const Widget& w, std::int32_t x) {
  const auto* h = hit_widget(w, x);
  return h ? h->module : std::nullopt;
}

}  // namespace nbar::layout
