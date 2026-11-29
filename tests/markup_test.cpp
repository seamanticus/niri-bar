// Compile-time checks of the Pango markup subset: tags, span attributes, entities, nesting,
// sizes, font descriptions, rejected markup, escaping, and the real config's markup.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "modules/modules.hpp"
#include "text/markup.hpp"

namespace {

using namespace nbar;
using markup::Attrs;
using markup::Rgba;
using markup::Run;

constexpr std::vector<Run> runs(std::string_view m) { return markup::parse(m).value_or(std::vector<Run>{{"<error>", {}}}); }
constexpr Attrs with(auto&& f) {
  Attrs a;
  f(a);
  return a;
}

// evidence: witnesses (the real config: the language module's text_transform)
static_assert(runs("<span text_transform='uppercase'>us</span>") ==
              std::vector<Run>{{"US", with([](Attrs& a) { a.transform = markup::Transform::upper; })}});

// evidence: witnesses (the real calendar formats: colour, bold, underline nested; neighbours merged)
constexpr bool calendar_markup() {
  const auto r = runs("<span color='#ffff00'><b><u>17</u></b></span> 18");
  const auto today = with([](Attrs& a) { a.fg = Rgba{255, 255, 0, 255}, a.weight = 700, a.underline = true; });
  return r == std::vector<Run>{{"17", today}, {" 18", {}}};
}
static_assert(calendar_markup());

// evidence: witnesses (adjacent pieces with equal attributes become one run: fewer runs to shape)
static_assert(runs("<b>a</b><b>b</b>c<span>d</span>").size() == 2 && runs("<b>a</b><b>b</b>c<span>d</span>")[0].text == "ab");

// evidence: witnesses (the real tooltip-format: size in points, a font description's family)
constexpr bool tooltip_span() {
  const auto r = runs("<span size='11pt' font='JetBrainsMono Nerd Font'>x</span>");
  return r.size() == 1 && r[0].attrs.size.px(16) == 15 /* 11pt at 96 dpi = 14.67px */ &&
         r[0].attrs.family == std::vector<std::string>{"JetBrainsMono Nerd Font"};
}
static_assert(tooltip_span());

// evidence: witnesses (every tag; closing restores the attributes outside)
constexpr bool tags() {
  const auto r = runs("a<i>b</i><s>c</s><tt>d</tt><big>e</big><small>f</small>g");
  return r.size() == 7 && r[0].attrs == Attrs{} && r[1].attrs.italic == true && r[2].attrs.strike &&
         r[3].attrs.family == std::vector<std::string>{"monospace"} && r[4].attrs.size.px(10) == 12 &&
         r[5].attrs.size.px(12) == 10 && r[6].attrs == Attrs{};
}
static_assert(tags());

// evidence: witnesses (colours: #rgb, #rrggbb, #rrggbbaa, 12-digit, a name; alpha as a percentage)
static_assert(markup::detail::colour("#abc") == Rgba{0xaa, 0xbb, 0xcc, 255});
static_assert(markup::detail::colour("#2299ff") == Rgba{0x22, 0x99, 0xff, 255});
static_assert(markup::detail::colour("#2299ff80") == Rgba{0x22, 0x99, 0xff, 0x80});
static_assert(markup::detail::colour("#ffff80800000") == Rgba{255, 0x80, 0, 255});  // 16 bits per channel, high byte kept
static_assert(markup::detail::colour("#fff808000") == Rgba{0xff, 0x80, 0x00, 255});  // 12 bits per channel
static_assert(markup::detail::colour("Red") == Rgba{255, 0, 0, 255} && !markup::detail::colour("#12") &&
              !markup::detail::colour("nonsense"));
static_assert(runs("<span alpha='50%' bgcolor='black'>x</span>")[0].attrs ==
              with([](Attrs& a) { a.fg_alpha = 128, a.bg = Rgba{0, 0, 0, 255}; }));

// evidence: witnesses (sizes: points, px, %, 1024ths of a point, keywords, relative nesting)
static_assert(runs("<span size='12px'>x</span>")[0].attrs.size.px(99) == 12);
static_assert(runs("<span size='150%'>x</span>")[0].attrs.size.px(16) == 24);
static_assert(runs("<span size='12288'>x</span>")[0].attrs.size.px(99) == 16);  // 12pt = 16px
static_assert(runs("<span size='x-large'>x</span>")[0].attrs.size.px(10) == 14);
static_assert(runs("<span size='20px'><small>x</small></span>")[0].attrs.size.px(99) == 17);

// evidence: witnesses (sizes from scripts are bounded: huge %, nested larger, the cap itself)
static_assert(runs("<span size='1000px'><span size='1000%'>x</span></span>")[0].attrs.size.px(16) == markup::Size::max_px);
static_assert(runs("<span size='1000%'><span size='1000%'><span size='1000%'>x</span></span></span>")[0]
                  .attrs.size.px(16) == markup::Size::max_px);
static_assert(runs("<big><big><big><big><big><big><big><big><big><big><big><big><big><big><big><big><big><big><big><big>"
                   "<big><big><big><big><big><big><big><big><big><big><big><big><big><big><big><big><big><big><big><big>"
                   "<big><big><big><big><big><big><big><big><big><big><big><big><big><big><big><big><big><big><big><big>x"
                   "</big></big></big></big></big></big></big></big></big></big></big></big></big></big></big></big></big></big></big></big>"
                   "</big></big></big></big></big></big></big></big></big></big></big></big></big></big></big></big></big></big></big></big>"
                   "</big></big></big></big></big></big></big></big></big></big></big></big></big></big></big></big></big></big></big></big>")[0]
                  .attrs.size.px(16) == markup::Size::max_px);
static_assert(markup::Size{64 * 1000, 1000}.px(1) == 1000 && markup::Size{std::nullopt, 1}.px(16) == 1);

// evidence: witnesses (weights by name and number; style; a font description with style and size)
static_assert(runs("<span weight='light'>x</span>")[0].attrs.weight == 300);
static_assert(runs("<span weight='600'>x</span>")[0].attrs.weight == 600);
static_assert(runs("<span style='italic'>x</span>")[0].attrs.italic == true);
constexpr bool font_desc() {
  const auto a = runs("<span font='Sans, Serif Bold Italic 10'>x</span>")[0].attrs;
  return a.family == std::vector<std::string>{std::string{"Sans"}, std::string{"Serif"}} && a.weight == 700 &&
         a.italic == true && a.size.px(99) == 13;
}
static_assert(font_desc());

// evidence: witnesses (entities, numeric references, an entity inside an attribute)
static_assert(markup::plain(runs("a &amp; b &lt;c&gt; &#x263A; &#65;")) == "a & b <c> \u263A A");
static_assert(runs("<span color=\"&#x23;fff\">x</span>")[0].attrs.fg == Rgba{255, 255, 255, 255});

// evidence: witnesses (text_transform: lowercase, capitalize across runs)
static_assert(markup::plain(runs("<span text_transform='lowercase'>AbC</span>")) == "abc");
static_assert(markup::plain(runs("<span text_transform='capitalize'>hello <b>big</b> world</span>")) == "Hello Big World");

// evidence: witnesses (rejected: unknown tag, unknown attribute, bad value, unbalanced, stray &, unquoted)
static_assert(!markup::parse("<blink>x</blink>") && !markup::parse("<span colour='red'>x</span>") &&
              !markup::parse("<span color='nope'>x</span>") && !markup::parse("<b>x") && !markup::parse("x</b>") &&
              !markup::parse("<b><i>x</b></i>") && !markup::parse("a & b") && !markup::parse("<span color=red>x</span>") &&
              !markup::parse("<b class='x'>y</b>") && !markup::parse("<b"));
// evidence: witnesses (accepted attributes the bar does not draw keep the text)
static_assert(markup::plain(runs("<span rise='1000' letter_spacing='100'>x</span>")) == "x");

// evidence: witnesses (escape is the inverse of parsing plain text: every special character)
static_assert(markup::plain(runs(markup::escape("<a & 'b' \"c\">"))) == "<a & 'b' \"c\">");

// evidence: witnesses (max-length on runs: the cut falls inside a styled run, the ellipsis keeps its style)
constexpr bool limited() {
  const auto r = modules::limit_runs(runs("ab<b>cdef</b>"), 4);
  return markup::plain(r) == "abc\u2026" && r.back().attrs.weight == 700;
}
static_assert(limited());

}  // namespace
