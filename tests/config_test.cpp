// Compile-time checks of the JSONC parser, the reflection mapper and the bar loader. The
// real-world cases read tests/data/config.jsonc, a copy of the Waybar config this bar replaces,
// with signals and script paths renamed from waybar to niri-bar.

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "config/bar.hpp"
#include "config/json.hpp"
#include "config/map.hpp"

namespace {

using namespace nbar;
using json::Number;

constexpr unsigned char config_bytes[] = {
#embed "data/config.jsonc"
};
constexpr auto config_chars = [] {
  std::array<char, sizeof config_bytes> a{};
  for (std::size_t i = 0; i < a.size(); ++i) a[i] = std::bit_cast<char>(config_bytes[i]);
  return a;
}();
constexpr std::string_view config_text{config_chars.data(), config_chars.size()};

constexpr std::optional<Number> num(std::string_view s) {
  const auto v = json::parse(s);
  if (!v || !v->number()) return std::nullopt;
  return *v->number();
}

// evidence: witnesses (canonical decimals: equal values from different spellings, -0, limits)
static_assert(num("1") == num("1.0") && num("1") == num("10e-1") && num("1") == num("0.1e1"));
static_assert(num("-0") == num("0") && num("0") == num("0.000e5"));
static_assert(num("0.5") != num("0.05"));
static_assert(num("999999999999999999")->integer() == 999'999'999'999'999'999);
static_assert(num("1000000000000000000000")->integer() == std::nullopt);  // exact, but past int64
static_assert(num("-9223372036854775808") == std::nullopt);                // 19 significant digits
static_assert(num("1.5")->integer() == std::nullopt && num("-12")->integer() == -12);
// Rounding half away from zero at two decimals, as CSS alpha will use it.
static_assert(num("0.125")->scaled(2) == 13 && num("-0.125")->scaled(2) == -13 && num("0.124")->scaled(2) == 12);
static_assert(num("1e-30")->scaled(2) == 0 && num("3")->scaled(2) == 300);

constexpr bool parses_to_string(std::string_view in, std::string_view want) {
  const auto v = json::parse(in);
  return v && v->string() && *v->string() == want;
}

// evidence: witnesses (every escape, a surrogate pair, raw UTF-8 passes through)
static_assert(parses_to_string(R"("a\"\\\/\b\f\n\r\t")", "a\"\\/\b\f\n\r\t"));
static_assert(parses_to_string(R"("\u00b0\uD83D\uDE00")", "\u00b0\U0001F600"));
static_assert(parses_to_string("\"\U000F0079 82%\"", "\U000F0079 82%"));

// evidence: witnesses (JSONC: both comment styles, trailing commas, comments where values go)
constexpr bool jsonc() {
  const auto v = json::parse(R"(/* head */ { "a" : [1, 2, /* in */ 3,], // tail
    "b": {"c": true,}, } // end)");
  if (!v || !v->object() || v->object()->size() != 2) return false;
  const auto* a = v->find("a");
  return a && a->array() && a->array()->size() == 3 && v->find("b")->find("c")->boolean() &&
         *v->find("b")->find("c")->boolean();
}
static_assert(jsonc());

// evidence: witnesses (positions are 1-based line and byte column; == ignores them)
static_assert(json::parse("\n  [\n    7]")->array()->front().line == 3);
static_assert(json::parse("\n  [\n    7]")->array()->front().column == 5);
static_assert(json::parse("[7]") == json::parse("\n\n [ 7 ]"));

constexpr json::Error error_of(std::string_view in) {
  const auto v = json::parse(in);
  return v ? json::Error{0, 0, "parsed"} : v.error();
}
constexpr bool fails_at(std::string_view in, std::uint32_t line, std::uint32_t column) {
  const auto e = error_of(in);
  return e.line == line && e.column == column && e.message != "parsed";
}

// evidence: witnesses (every rejected class, with where it is reported)
static_assert(fails_at("", 1, 1));                       // empty
static_assert(fails_at("\"abc", 1, 5));                  // unterminated string
static_assert(fails_at("\"a\nb\"", 1, 3));               // line break in a string
static_assert(fails_at("\"\\x\"", 1, 3));                // unknown escape
static_assert(fails_at("\"\\u12g4\"", 1, 6));            // bad \u
static_assert(fails_at("\"\\uD800\"", 1, 8));            // lone high surrogate
static_assert(fails_at("\"\\uDC00\"", 1, 8));            // lone low surrogate
static_assert(fails_at("012", 1, 1));                    // leading zero
static_assert(fails_at("1.", 1, 3));                     // no digit after the point
static_assert(fails_at("1e", 1, 3));                     // no exponent digit
static_assert(fails_at("[1 2]", 1, 4));                  // missing comma
static_assert(fails_at("{\"a\" 1}", 1, 6));              // missing colon
static_assert(fails_at("{a: 1}", 1, 2));                 // unquoted key
static_assert(fails_at("{\"a\":1,\n \"a\":2}", 2, 2));   // duplicate key, at the second one
static_assert(fails_at("[1] x", 1, 5));                  // trailing text
static_assert(fails_at("[1] /* open", 1, 5));            // unterminated comment
static_assert(fails_at("tru", 1, 1));                    // truncated literal
constexpr std::string deep(int n) { return std::string(static_cast<std::size_t>(n), '[') + std::string(static_cast<std::size_t>(n), ']'); }
static_assert(json::parse(deep(17)).has_value());
static_assert(fails_at(deep(18), 1, 18));                // 16 levels below the root

// Mapper: a module section as a later step will read it.
enum class Mode : std::uint8_t { month, year };
struct Calendar {
  Mode mode = Mode::year;
  std::int32_t mode_mon_col = 1;
};
struct Clock {
  std::string format = "{:%H:%M}";
  std::optional<std::string> tooltip_format;
  bool format_icons = true;
  Calendar calendar;
  json::Value actions;
};

constexpr std::optional<Clock> clock_from(std::string_view text, std::vector<config::Diagnostic>& w) {
  const auto v = json::parse(text);
  if (!v) return std::nullopt;
  auto c = config::read<Clock>(*v, "clock", w);
  return c ? std::optional{*c} : std::nullopt;
}

// evidence: witnesses (names, nested struct, enum by name, defaults kept, raw value, unknown keys)
constexpr bool maps_struct() {
  std::vector<config::Diagnostic> w;
  const auto c = clock_from(R"({"format": "{:%b}", "calendar": {"mode": "month", "mode-mon-col": 3, "weeks-pos": ""},
                                "actions": {"on-scroll-up": "shift_up"}, "format-icons": false, "colour": 1})", w);
  return c && c->format == "{:%b}" && !c->tooltip_format && !c->format_icons && c->calendar.mode == Mode::month &&
         c->calendar.mode_mon_col == 3 && c->actions.find("on-scroll-up") && w.size() == 2 &&
         w[0].message == "clock: unknown key \"colour\"" && w[1].message == "clock.calendar: unknown key \"weeks-pos\"";
}
static_assert(maps_struct());

constexpr std::string map_error(std::string_view text) {
  std::vector<config::Diagnostic> w;
  const auto v = json::parse(text);
  const auto c = config::read<Clock>(*v, "clock", w);
  return c ? "ok" : c.error().message;
}

// evidence: witnesses (every rejected type, with the path to the key)
static_assert(map_error(R"({"format": 3})") == "clock.format: expected a string");
static_assert(map_error(R"({"format-icons": "no"})") == "clock.format-icons: expected true or false");
static_assert(map_error(R"({"calendar": {"mode": "week"}})") ==
              "clock.calendar.mode: expected one of \"month\", \"year\"");
static_assert(map_error(R"({"calendar": {"mode-mon-col": 1.5}})") == "clock.calendar.mode-mon-col: expected a whole number");
static_assert(map_error(R"({"calendar": {"mode-mon-col": 2147483648}})") ==
              "clock.calendar.mode-mon-col: expected a whole number");
static_assert(map_error(R"({"calendar": []})") == "clock.calendar: expected an object");
static_assert(map_error(R"([])") == "clock: expected an object");

// proof: exhaustive (enum_from inverts the enumerator names of Position and wl::Layer)
static_assert(config::enum_from<config::Position>("top") == config::Position::top);
static_assert(config::enum_from<config::Position>("bottom") == config::Position::bottom);
static_assert(config::enum_from<config::Position>("left") == std::nullopt);
static_assert(config::enum_from<wl::Layer>("background") == wl::Layer::background &&
              config::enum_from<wl::Layer>("bottom") == wl::Layer::bottom &&
              config::enum_from<wl::Layer>("top") == wl::Layer::top &&
              config::enum_from<wl::Layer>("overlay") == wl::Layer::overlay);

// evidence: witnesses (the real config: every bar setting, every section, no warnings)
constexpr bool real_config() {
  std::vector<config::Diagnostic> w;
  const auto c = config::load(config_text, w);
  if (!c || !w.empty()) return false;
  const auto& b = c->bar;
  const std::vector<std::string> right{"network",        "pulseaudio",   "backlight",        "niri/language",
                                       "custom/pacman",  "group/hardware", "custom/crypto",  "custom/moonphase",
                                       "power-profiles-daemon", "battery", "clock"};
  return b.layer == wl::Layer::top && b.position == config::Position::top && b.height == 24 && b.spacing == 0 &&
         !b.fixed_center && b.exclusive && b.modules_left == std::vector<std::string>{"niri/workspaces", "niri/window"} &&
         b.modules_center.empty() && b.modules_right == right && c->sections.size() == 13 &&
         c->section("custom/pacman") && !c->section("custom/moonphase") && c->section("cpu") && !c->section("height");
}
static_assert(real_config());

constexpr std::vector<std::string> load_warnings(std::string_view text) {
  std::vector<config::Diagnostic> w;
  (void)config::load(text, w);
  std::vector<std::string> out;
  for (const auto& d : w) out.push_back(d.message);
  return out;
}
constexpr std::string load_error(std::string_view text) {
  std::vector<config::Diagnostic> w;
  const auto c = config::load(text, w);
  return c ? "ok" : c.error().message;
}

// evidence: witnesses (group members count as used; unused sections, include and unknown keys warn)
static_assert(load_warnings(R"({"modules-left": ["group/g"], "group/g": {"modules": ["cpu"]}, "cpu": {}})").empty());
static_assert(load_warnings(R"({"modules-left": [], "cpu": {}, "include": ["x"]})") ==
              std::vector<std::string>{"section \"cpu\" is not in any modules list",
                                       "\"include\" is not supported; its files are not read"});
// evidence: witnesses (rejected: list of bars, non-object, bad position, height out of range)
static_assert(load_error("[{}]") == "a list of bars is not supported; use one bar object");
static_assert(load_error("3") == "expected the bar object");
static_assert(load_error(R"({"position": "left"})") == "bar.position: expected one of \"top\", \"bottom\"");
static_assert(load_error(R"({"height": 0})") == "bar.height: expected 1 to 1000");
static_assert(load_error(R"({"spacing": -1})") == "bar.spacing: expected 0 to 1000");
static_assert(load_error(R"({"height": 24})") == "ok");

}  // namespace
