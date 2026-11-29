// Compile-time checks of the CSS subset. The real-world cases read tests/data/style.css, a
// copy of the Waybar stylesheet this bar replaces, with #waybar renamed #niri-bar.

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "style/css.hpp"

namespace {

using namespace nbar;
using style::Node;
using style::Rgba;

constexpr unsigned char style_bytes[] = {
#embed "data/style.css"
};
constexpr auto style_chars = [] {
  std::array<char, sizeof style_bytes> a{};
  for (std::size_t i = 0; i < a.size(); ++i) a[i] = std::bit_cast<char>(style_bytes[i]);
  return a;
}();
constexpr std::string_view style_text{style_chars.data(), style_chars.size()};

constexpr std::optional<style::Stylesheet> sheet(std::string_view css) {
  std::vector<style::Diagnostic> w;
  auto s = style::parse(css, w);
  return s ? std::optional{*s} : std::nullopt;
}

constexpr std::optional<Rgba> color_of(std::string_view value) {
  const auto s = sheet("@define-color c #102030; a { color: " + std::string{value} + "; }");
  if (!s) return std::nullopt;
  const std::array path{Node{"a", "", {}}};
  return s->computed(path).color;
}

// evidence: witnesses (every colour form, alpha rounding, @names, rejected forms)
static_assert(color_of("#abc") == Rgba{0xAA, 0xBB, 0xCC, 0xFF});
static_assert(color_of("#abcd") == Rgba{0xAA, 0xBB, 0xCC, 0xDD});
static_assert(color_of("#A1B2C3") == Rgba{0xA1, 0xB2, 0xC3, 0xFF});
static_assert(color_of("#a1b2c3d4") == Rgba{0xA1, 0xB2, 0xC3, 0xD4});
static_assert(color_of("rgb(1, 2, 3)") == Rgba{1, 2, 3, 255});
static_assert(color_of("rgba(80, 80, 80, 0.5)") == Rgba{80, 80, 80, 128});  // 127.5 rounds up
static_assert(color_of("rgba(0, 0, 0, 0.02)") == Rgba{0, 0, 0, 5});         // 5.1
static_assert(color_of("rgba(0,0,0,1)") == Rgba{0, 0, 0, 255} && color_of("RGBA(0, 0, 0, 0)") == Rgba{0, 0, 0, 0});
static_assert(color_of("@c") == Rgba{0x10, 0x20, 0x30, 0xFF} && color_of("transparent") == Rgba{0, 0, 0, 0});
static_assert(!color_of("#12") && !color_of("#ggg") && !color_of("rgb(256, 0, 0)") && !color_of("rgb(1, 2)") &&
              !color_of("rgba(0, 0, 0, 1.5)") && !color_of("rgb(-1, 0, 0)") && !color_of("@missing") &&
              !color_of("red") && !color_of("rgb(1.5, 0, 0)"));

constexpr style::Style style_at(std::string_view css, std::span<const Node> path) {
  return sheet(css).transform([&](const style::Stylesheet& s) { return s.computed(path); }).value_or(style::Style{});
}

// The nodes for the battery label inside the right box.
constexpr std::array<Node, 3> battery_path(std::vector<std::string_view> classes) {
  return {Node{"window", "niri-bar", {}}, Node{"box", "modules-right", {}}, Node{"label", "battery", std::move(classes)}};
}

// evidence: witnesses (specificity beats order; order breaks ties; :not adds its argument's weight)
constexpr bool cascade() {
  constexpr std::string_view css = R"(
    #battery.critical:not(.charging) { color: #000001; }
    #battery.critical { color: #000002; }
    label { color: #000003; font-weight: 700; }
    #battery { font-weight: 200; }
    * { font-weight: 900; }
  )";
  const auto critical = battery_path({"critical", "discharging"});
  const auto charging = battery_path({"critical", "charging"});
  const auto plain = battery_path({});
  return style_at(css, critical).color == Rgba{0, 0, 1, 255} && style_at(css, charging).color == Rgba{0, 0, 2, 255} &&
         style_at(css, plain).color == Rgba{0, 0, 3, 255} && style_at(css, plain).font_weight == 200;
}
static_assert(cascade());

// evidence: witnesses (inheritance: colour and font from an ancestor; box properties do not inherit)
constexpr bool inheritance() {
  constexpr std::string_view css = "#niri-bar { color: #123456; font-size: 20px; padding: 3px; } #battery { margin: 2px; }";
  const auto s = style_at(css, battery_path({}));
  return s.color == Rgba{0x12, 0x34, 0x56, 255} && s.font_size == 20 && s.padding == style::Edges{} &&
         s.margin == style::Edges{2, 2, 2, 2};
}
static_assert(inheritance());

// evidence: witnesses (descendant vs child combinators, hover, lists, universal)
constexpr bool selectors() {
  const std::array ws{Node{"window", "niri-bar", {}}, Node{"box", "workspaces", {}}, Node{"button", "", {"active"}, true}};
  const auto c = [&](std::string_view sel) {
    return style_at(std::string{sel} + " { color: #010101; }", ws).color == Rgba{1, 1, 1, 255};
  };
  return c("#workspaces button") && c("#workspaces > button") && c("window button") && !c("window > button") &&
         c("button:hover") && c("#x, button.active") && c("*") && !c("button.urgent") && !c("#workspaces label") &&
         c("window>box>button") && !c("button:not(.active)");
}
static_assert(selectors());

// evidence: witnesses (shorthands expand to sides; border none; gradient direction)
constexpr bool shorthands() {
  const std::array n{Node{"a", "", {}}};
  const auto s = style_at(R"(a { margin: 1px 2px 3px; padding: 0 4px; border: 2px solid #ff0000;
                                 border-right: none; border-radius: 8px; min-width: 16px;
                                 background-image: linear-gradient(to top, #000, #fff); })", n);
  return s.margin == style::Edges{1, 2, 3, 2} && s.padding == style::Edges{0, 4, 0, 4} &&
         s.border_width == style::Edges{2, 0, 2, 2} && s.border_color[0] == Rgba{255, 0, 0, 255} &&
         s.border_radius == 8 && s.min_width == 16 && s.background_image &&
         s.background_image->direction == style::Direction::to_top && s.background_image->to == Rgba{255, 255, 255, 255};
}
static_assert(shorthands());

constexpr std::string decimal(std::uint32_t v) {
  std::string s;
  do s.insert(s.begin(), static_cast<char>('0' + v % 10)); while (v /= 10);
  return s;
}

constexpr std::string error_of(std::string_view css) {
  std::vector<style::Diagnostic> w;
  const auto s = style::parse(css, w);
  return s ? "ok" : decimal(s.error().line) + ":" + decimal(s.error().column) + " " + s.error().message;
}

// evidence: witnesses (every rejected class, with where it is reported)
static_assert(error_of("a { color: #12; }") == "1:5 not a colour: \"#12\"");
static_assert(error_of("a {\n  margin: 1 2px; }") == "2:3 not a length in px: \"1\"");
static_assert(error_of("a { padding: -1px; }") == "1:5 not a length in px: \"-1px\"");
static_assert(error_of("a { margin: 1px 1px 1px 1px 1px; }") == "1:5 margin takes 1 to 4 values");
static_assert(error_of("a:focus { }") == "1:1 unsupported pseudo-class :focus");
static_assert(error_of("a { color: red; ") == "1:5 expected '}'");
static_assert(error_of("a { color #fff; }") == "1:5 expected ':' in a declaration");
static_assert(error_of("/* open") == "1:1 unterminated comment");
static_assert(error_of("a b") == "1:1 expected '{' after the selector");
static_assert(error_of("> a { }") == "1:1 a selector cannot start with '>'");
static_assert(error_of("a, { }") == "1:1 empty selector" && error_of("a,,b { }") == "1:1 empty selector");
static_assert(error_of("a { font-weight: heavy; }") == "1:5 font-weight: expected normal, bold or 1 to 1000");
static_assert(error_of("a { background-image: url(x.png); }") ==
              "1:5 only none and linear-gradient() are supported: \"url(x.png)\"");
static_assert(error_of("a { color: @nope; }") == "1:5 undefined colour @nope");

constexpr std::vector<std::string> warnings_of(std::string_view css) {
  std::vector<style::Diagnostic> w;
  (void)style::parse(css, w);
  std::vector<std::string> out;
  for (const auto& d : w) out.push_back(d.message);
  return out;
}

// evidence: witnesses (skipped silently: animations, transitions, keyframes, shadows set to none)
static_assert(warnings_of(R"(* { transition: none; animation-name: blink; box-shadow: none; }
                             @keyframes blink { to { color: #fff; } } a { color: #fff; })").empty());
// evidence: witnesses (warned: unsupported properties and at-rules, !important)
static_assert(warnings_of("a { opacity: 0.5; box-shadow: 0 0 2px #000; } @import 'x.css';") ==
              std::vector<std::string>{"opacity is not supported and is ignored",
                                       "box-shadow is not supported and is ignored",
                                       "@import is not supported and is skipped"});
static_assert(warnings_of("a { color: #fff !important; }") == std::vector<std::string>{"!important is ignored on color"});

// evidence: witnesses (the real stylesheet: no warnings, and what four of its nodes resolve to)
constexpr bool real_style() {
  std::vector<style::Diagnostic> w;
  const auto s = style::parse(style_text, w);
  if (!s || !w.empty()) return false;
  const std::array bar{Node{"window", "niri-bar", {}}};
  const auto b = s->computed(bar);
  const std::array active{Node{"window", "niri-bar", {}}, Node{"box", "workspaces", {}}, Node{"button", "", {"active"}}};
  const auto a = s->computed(active);
  const auto crit = s->computed(battery_path({"critical", "discharging"}));
  const auto charging = s->computed(battery_path({"critical", "charging"}));
  return b.font_family == std::vector<std::string>{"JetBrainsMono Nerd Font Propo"} && b.font_size == 16 &&
         b.font_weight == 300 && b.color == Rgba{0xCC, 0xCC, 0xCC, 255} &&
         b.background_image == style::Gradient{{80, 80, 80, 128}, {0, 0, 0, 5}} &&
         b.border_width == style::Edges{1, 1, 1, 1} && b.border_color[0] == Rgba{0x66, 0x66, 0x66, 255} &&
         a.font_weight == 900 && a.color == Rgba{0x22, 0x22, 0x22, 255} && a.background == Rgba{200, 200, 200, 255} &&
         a.padding == style::Edges{0, 4, 0, 4} && a.border_width.right == 1 &&
         crit.background == Rgba{0xF7, 0x76, 0x8E, 255} && crit.color == Rgba{255, 255, 255, 255} &&
         crit.font_weight == 200 && crit.margin == style::Edges{1, 0, 1, 0} &&
         charging.background == Rgba{0x36, 0x36, 0x36, 255} && charging.min_width == 20;  // the module rule's @bgModules
}
static_assert(real_style());

// evidence: witnesses (defaults under the user's sheet: the user's rule wins a tie, defaults fill the rest)
constexpr bool layered() {
  std::vector<style::Diagnostic> w;
  // Two default rules, so an unshifted user rule (order 0) would sort before the second (order 1).
  const auto defaults = style::parse("tooltip { padding: 6px; } tooltip { color: #ffffff; }", w);
  const auto user = style::parse("tooltip { color: #111111; }", w);
  if (!defaults || !user) return false;
  const auto s = user->under(*defaults);
  const std::array tip{Node{"tooltip", "", {}}};
  const auto st = s.computed(tip);
  return st.color == Rgba{0x11, 0x11, 0x11, 255} && st.padding == style::Edges{6, 6, 6, 6};
}
static_assert(layered());

}  // namespace
