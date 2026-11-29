// Compile-time checks of format strings, script output, icons, markup and the layout. The
// real-world cases are the formats and scripts of tests/data/config.jsonc.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "config/bar.hpp"
#include "config/json.hpp"
#include "config/map.hpp"
#include "format.hpp"
#include "layout.hpp"
#include "modules/bar.hpp"
#include "modules/modules.hpp"
#include "modules/network.hpp"
#include "modules/pulseaudio.hpp"
#include "modules/system.hpp"
#include "style/css.hpp"

namespace {

using namespace nbar;
using format::Template;

constexpr json::Number num(std::string_view s) { return *json::parse(s)->number(); }

constexpr std::string render(std::string_view fmt, std::string_view text, std::string_view n = "0") {
  auto t = Template::parse(fmt);
  if (!t) return "error: " + t.error();
  return t->render(
      [&](std::string_view f) -> format::Arg {
        if (f == "n") return num(n);
        return std::string{text};
      },
      [](const std::string& spec) { return "<" + spec + ">"; });
}

// evidence: witnesses (the formats of the real config)
static_assert(render("{}", "x") == "x");
static_assert(render(" {} ", "firefox") == " firefox ");
static_assert(render("{:%b-%d %a %H:%M}", "") == "<%b-%d %a %H:%M>");
static_assert(render("{n:>2}", "", "7") == " 7" && render("{n:>2}", "", "42") == "42");  // cpu usage
static_assert(render("{n:0.1f}", "", "11.26") == "11.3");                               // memory used
static_assert(render("{n}°C", "", "54") == "54°C");                                     // temperature

// evidence: witnesses (fmt's spec: fill, alignment, zero padding, precision, braces)
static_assert(render("{n:05}", "", "-42") == "-0042");
static_assert(render("{n:*^7.2f}", "", "3.14159") == "*3.14**");
static_assert(render("{:<4}|", "ab") == "ab  |" && render("{:>4}", "ab") == "  ab" && render("{:4}", "ab") == "ab  ");
static_assert(render("{n:4}", "", "5") == "   5");                     // numbers align right by default
static_assert(render("{:─^5}", "a") == "──a──");                       // a multi-byte fill
static_assert(render("{:.2}", "héllo") == "hé");                      // string precision counts code points
static_assert(render("{n:.0f}", "", "2.5") == "3" && render("{n:.0f}", "", "-2.5") == "-3");  // half away from zero
static_assert(render("{n:.2f}", "", "0.005") == "0.01" && render("{n:.1f}", "", "-0.04") == "0.0");
static_assert(render("{{}} {}", "x") == "{} x");
// evidence: witnesses (rejected formats)
static_assert(render("{", "").starts_with("error: unclosed '{'"));
static_assert(render("}", "").starts_with("error: unmatched '}'"));
static_assert(render("{a-b}", "").starts_with("error: bad field name"));
static_assert(render("{:x}", "").starts_with("error: unsupported format spec"));
static_assert(render("{n:%H}", "").starts_with("error: a time spec takes no name"));

// evidence: witnesses (Waybar's name split)
static_assert(modules::split_name("custom/crypto") == modules::Name{"custom", "custom-crypto", ""});
static_assert(modules::split_name("group/hardware") == modules::Name{"group", "hardware", ""});
static_assert(modules::split_name("niri/workspaces") == modules::Name{"niri/workspaces", "workspaces", ""});
static_assert(modules::split_name("clock#utc") == modules::Name{"clock", "clock", "utc"});

// evidence: witnesses (crypto's line, a class array, the last good line wins, bad lines skipped)
constexpr bool json_output() {
  const auto crypto = modules::parse_json_output(
      R"({ "text" : "\uf15a 97412" , "tooltip" : "BTC QUOTE and NODE STATUS" , "class" : "stale" })" "\n");
  const auto many = modules::parse_json_output("{\"text\": \"a\", \"class\": [\"x\", \"\", \"y\"], \"percentage\": 49.5}\n"
                                               "not json\n{\"text\": \"b\"\n");
  return crypto && crypto->text == "\uf15a 97412" && crypto->tooltip == "BTC QUOTE and NODE STATUS" &&
         crypto->classes == std::vector<std::string>{"stale"} && many && many->text == "a" &&
         many->classes == std::vector<std::string>{"x", "y"} && many->percentage == 50 &&
         !modules::parse_json_output("[1]\n\n").has_value();
}
static_assert(json_output());

// evidence: witnesses (plain output: one, two and three lines)
static_assert(modules::parse_plain_output("12\n") == modules::Output{"12", "12", "", {}, 0});
static_assert(modules::parse_plain_output("12\ntip\nwarn\nignored") == modules::Output{"12", "tip", "", {"warn"}, 0});

// evidence: witnesses (lines split across reads, a runaway line dropped, the cap; cap 8 for the constexpr budget)
constexpr bool line_buffer() {
  modules::LineBuffer b{8};
  if (!b.feed("ab").empty() || b.feed("c\nd\ne") != std::vector<std::string>{"abc", "d"}) return false;
  if (b.feed("1234567\n") != std::vector<std::string>{"e1234567"}) return false;  // exactly the cap: kept
  return b.feed("123456789").empty() && b.feed("\nok\n") == std::vector<std::string>{"ok"};
}
static_assert(line_buffer());

// evidence: witnesses (the battery's 5 icons by percentage; object by alt, then default)
constexpr bool icons() {
  const auto five = *json::parse(R"(["0", "1", "2", "3", "4"])");
  const auto obj = *json::parse(R"({"default": "d", "performance": "p"})");
  const auto arr_default = *json::parse(R"({"default": ["lo", "hi"]})");
  return modules::icon(five, 0, {}) == "0" && modules::icon(five, 19, {}) == "0" && modules::icon(five, 20, {}) == "1" &&
         modules::icon(five, 99, {}) == "4" && modules::icon(five, 100, {}) == "4" && modules::icon(five, -5, {}) == "0" &&
         modules::icon(obj, 0, {"performance"}) == "p" && modules::icon(obj, 0, {"balanced"}) == "d" &&
         modules::icon(arr_default, 75, {}) == "hi" && modules::icon(*json::parse("false"), 50, {}).empty();
}
static_assert(icons());

// evidence: witnesses (an alt's array indexed by percentage; threshold objects; max narrows the steps)
constexpr bool icons_more() {
  const auto by_alt = *json::parse(R"({"charging": ["c0", "c1"], "default": ["d0", "d1"]})");
  const auto thresholds = *json::parse(R"([{"icon": "cool", "max": 50}, {"icon": "warm", "max": 80}, {"icon": "bad"}])");
  const auto three = *json::parse(R"(["a", "b", "c"])");
  return modules::icon(by_alt, 70, {"charging"}) == "c1" && modules::icon(by_alt, 10, {"", "x"}) == "d0" &&
         modules::icon(thresholds, 50, {}) == "cool" && modules::icon(thresholds, 51, {}) == "warm" &&
         modules::icon(thresholds, 99, {}) == "warm" && modules::icon(three, 60, {}, 90) == "c" &&
         modules::icon(three, 29, {}, 90) == "a" && modules::icon(three, 60, {}) == "b" &&
         modules::icon(*json::parse(R"({"x": "y"})"), 10, {}).empty();
}
static_assert(icons_more());

// evidence: witnesses (markup: tags dropped, entities decoded, an unknown entity kept, unterminated tag)
static_assert(modules::markup_to_text("<span text_transform='uppercase'>us</span>") == "us");
static_assert(modules::markup_to_text("a &amp; b &lt;c&gt; &nbsp;") == "a & b <c> &nbsp;");
static_assert(modules::markup_to_text("x <b") == "x ");

// evidence: witnesses (max-length ellipsis by code points; seconds in a strftime spec)
static_assert(modules::limit("firefox", 4) == "fir\u2026" && modules::limit("abc", 3) == "abc" && modules::limit("é", std::nullopt) == "é");
static_assert(modules::limit("héllo", 3) == "hé\u2026");
static_assert(!modules::shows_seconds("%b-%d %a %H:%M") && modules::shows_seconds("%H:%M:%S") && modules::shows_seconds("%T") &&
              !modules::shows_seconds("%%S") && modules::shows_seconds("%OS"));

// A label of given text width with the given box model.
constexpr layout::Widget label(std::int32_t text_width, style::Edges margin, style::Edges padding, std::int32_t min_width = 0) {
  layout::Widget w;
  w.element = "label", w.text = "x", w.text_width = text_width;
  w.style.margin = margin, w.style.padding = padding, w.style.min_width = min_width;
  return w;
}
constexpr layout::Widget section(std::vector<layout::Widget> children) {
  layout::Widget w;
  w.element = "box";
  w.children = std::move(children);
  return w;
}

// evidence: witnesses (box model widths; sections at the edges; spacing only between visible modules)
constexpr bool box_model() {
  layout::Widget root;
  root.element = "window";
  root.style.border_width = {1, 1, 1, 1};
  auto hidden = label(0, {}, {});
  hidden.text.clear();
  root.children = {section({label(30, {0, 2, 0, 1}, {0, 4, 0, 4}), hidden, label(10, {}, {})}), section({}),
                   section({label(20, {}, {}, 26)})};
  layout::layout(root, 200, 5, true);
  const auto& l = root.children[0];
  const auto& r = root.children[2];
  return l.x == 1 && l.children[0].width == 41 && l.children[0].x == 1 && l.children[2].x == 1 + 41 + 5 &&
         l.width == 41 + 5 + 10 && r.width == 26 && r.x == 200 - 1 - 26 && r.children[0].x == r.x &&
         root.children[1].width == 0;
}
static_assert(box_model());

// evidence: witnesses (fixed-center centres on the bar, otherwise in the gap; never overlaps)
constexpr std::int32_t center_x(bool fixed, std::int32_t left_width, std::int32_t right_width) {
  layout::Widget root;
  root.element = "window";
  root.children = {section({label(left_width, {}, {})}), section({label(20, {}, {})}), section({label(right_width, {}, {})})};
  layout::layout(root, 200, 0, fixed);
  return root.children[1].x;
}
static_assert(center_x(true, 10, 50) == 90);
static_assert(center_x(false, 10, 50) == 10 + (150 - 10 - 20) / 2);  // the gap is 10..150
static_assert(center_x(true, 120, 10) == 120);  // the left section would cover the centre: pushed right

// evidence: witnesses (the real style on the real tree: #custom-crypto's colour and the module rule)
constexpr bool styled() {
  std::vector<style::Diagnostic> w;
  const auto sheet = style::parse(R"(@define-color bgModules #363636;
    #niri-bar { color: #cccccc; } #custom-crypto, #clock { padding: 0px 10px; background-color: @bgModules; }
    #custom-crypto { color: rgba(200, 130, 0, 1); } #custom-crypto.stale { color: #777777; })", w);
  if (!sheet) return false;
  layout::Widget root;
  root.element = "window", root.id = "niri-bar";
  auto crypto = label(0, {}, {});
  crypto.id = "custom-crypto";
  crypto.classes = {"stale"};
  root.children = {section({crypto})};
  std::vector<style::Node> path;
  layout::cascade(*sheet, root, path);
  const auto& s = root.children[0].children[0].style;
  return s.color == style::Rgba{0x77, 0x77, 0x77, 255} && s.padding == style::Edges{0, 10, 0, 10} &&
         s.background == style::Rgba{0x36, 0x36, 0x36, 255} && root.children[0].style.color == style::Rgba{0xCC, 0xCC, 0xCC, 255};
}
static_assert(styled());

// evidence: witnesses (:hover reaches the hovered workspace button and its ancestors only; another
// workspace of the same module and a sibling module stay unhovered; uses_hover sees :not(:hover))
constexpr bool hover() {
  std::vector<style::Diagnostic> w;
  const auto sheet = style::parse("#workspaces button:hover { color: #010101; } box:hover { color: #020202; }", w);
  if (!sheet || !sheet->uses_hover()) return false;
  layout::Widget root;
  root.element = "window";
  layout::Widget ws;
  ws.element = "box", ws.id = "workspaces", ws.module = 0;
  for (const std::uint64_t id : {1, 2}) {
    layout::Widget b;
    b.element = "button", b.module = 0, b.workspace = id;
    ws.children.push_back(b);
  }
  auto clock = label(0, {}, {});
  clock.id = "clock", clock.module = 1;
  root.children = {section({ws, clock})};
  if (!layout::mark_hover(root, {0, 2})) return false;
  std::vector<style::Node> path;
  layout::cascade(*sheet, root, path);
  const auto& box = root.children[0].children[0];
  const bool marked = root.hover && root.children[0].hover && box.hover && !box.children[0].hover &&
                      box.children[1].hover && !root.children[0].children[1].hover;
  const bool styled = box.children[1].style.color == style::Rgba{1, 1, 1, 255} &&
                      box.children[0].style.color == style::Rgba{2, 2, 2, 255};  // inherits from the hovered box
  layout::Widget miss = root;
  const auto plain = style::parse("label:not(:hover) { color: #030303; } #clock { color: #040404; }", w);
  return marked && styled && !layout::mark_hover(miss.children[0].children[1], {0, 2}) && plain && plain->uses_hover() &&
         !style::parse("#clock { color: #040404; }", w)->uses_hover();
}
static_assert(hover());

// evidence: witnesses (the script lifecycle: interval runs on schedule, output and exit in either order,
// a failing run hides, a run hanging two intervals is replaced, reruns; continuous lines and restarts)
constexpr bool script_interval() {
  using modules::Action;
  modules::Script s{10, modules::ReturnType::plain};
  if (s.begin(100) != Action::spawn) return false;
  s.spawned(true, 100);
  if (s.tick(105) != Action::none || s.rerun() != Action::none || s.due() != 120) return false;  // running: the hang deadline
  if (s.printed("7\n") || s.exited(0) || !s.closed() || s.running() || s.output()->text != "7") return false;
  if (s.tick(109) != Action::none || s.tick(110) != Action::spawn) return false;
  s.spawned(true, 110);
  if (s.exited(1) || !s.closed()) return false;                  // exit before close: done once both are in
  if (!s.failed() || s.running()) return false;                  // a failing run hides the module
  if (s.tick(120) != Action::spawn) return false;
  s.spawned(true, 120);                                           // hangs
  if (s.tick(130) != Action::none || s.tick(139) != Action::none) return false;
  if (s.due() != 140 || s.tick(140) != Action::restart) return false;
  s.abandon();
  if (s.closed() || s.exited(0)) return false;                    // the abandoned run reports nothing
  s.spawned(true, 140);
  if (s.printed("8") || s.closed() || !s.exited(0) || s.failed() || s.output()->text != "8") return false;  // close, then exit
  if (s.rerun() != Action::spawn) return false;
  s.spawned(false, 141);                                          // could not start
  return s.failed() && !s.running() && s.tick(150) == Action::spawn;
}
static_assert(script_interval());

constexpr bool script_continuous() {
  using modules::Action;
  modules::Script s{std::nullopt, modules::ReturnType::json};
  if (s.begin(0) != Action::spawn || s.due()) return false;
  s.spawned(true, 0);
  if (s.printed(R"({"text": "a")") || !s.printed("}\n") || s.output()->text != "a") return false;  // a line split in two
  if (s.printed("not json\n") || s.output()->text != "a") return false;
  if (s.tick(1'000'000) != Action::none || s.rerun() != Action::restart) return false;
  if (s.closed() || !s.exited(2) || !s.failed()) return false;   // exits failing: hidden, last line kept
  return s.output()->text == "a";
}
static_assert(script_continuous());

// evidence: witnesses (hit: border box only, the innermost module wins, gaps and hidden labels miss)
constexpr bool hits() {
  layout::Widget root;
  root.element = "window";
  auto a = label(10, {0, 2, 0, 2}, {});
  a.module = 0;
  auto b = label(10, {}, {});
  b.module = 2;
  auto gone = label(10, {}, {});
  gone.text.clear(), gone.module = 3;
  auto group = section({b, gone});
  group.module = 1;
  root.children = {section({a, group}), section({}), section({})};
  layout::layout(root, 200, 4, false);
  // a: outer 0..14, border box 2..12; spacing 14..18; group (b) 18..28
  return layout::hit(root, 1) == std::nullopt && layout::hit(root, 2) == 0 && layout::hit(root, 11) == 0 &&
         layout::hit(root, 12) == std::nullopt && layout::hit(root, 15) == std::nullopt &&
         layout::hit(root, 18) == 2 && layout::hit(root, 27) == 2 && layout::hit(root, 28) == std::nullopt &&
         layout::hit(root, 150) == std::nullopt;
}
static_assert(hits());

// proof: exhaustive (every wl::Input enumerator; each reads its own key; empty and unset keys do nothing)
constexpr bool commands() {
  modules::LabelKeys k;
  k.on_click = "1", k.on_click_middle = "2", k.on_click_right = "", k.on_click_backward = "4",
  k.on_click_forward = "5", k.on_scroll_up = "6", k.on_scroll_down = "7", k.on_scroll_left = "8";
  using wl::Input;
  return modules::command_for(k, Input::left) == "1" && modules::command_for(k, Input::middle) == "2" &&
         !modules::command_for(k, Input::right) && modules::command_for(k, Input::back) == "4" &&
         modules::command_for(k, Input::forward) == "5" && modules::command_for(k, Input::scroll_up) == "6" &&
         modules::command_for(k, Input::scroll_down) == "7" && modules::command_for(k, Input::scroll_left) == "8" &&
         !modules::command_for(k, Input::scroll_right);
}
static_assert(commands());

}  // namespace

// The real config's clock, custom and group sections read as their module configs, without
// warnings, and their formats parse. build() itself owns processes, so it is not constexpr.
namespace {

constexpr unsigned char config_bytes[] = {
#embed "data/config.jsonc"
};
constexpr std::string config_string() {
  std::string s;
  for (const auto b : config_bytes) s.push_back(static_cast<char>(b));
  return s;
}

// evidence: witnesses (every clock, custom, group, battery, backlight, cpu, memory, temperature, network and pulseaudio section of the real config)
constexpr bool real_sections() {
  std::vector<config::Diagnostic> w;
  const auto text = config_string();
  auto c = config::load(text, w);
  if (!c) return false;
  std::size_t customs = 0, power = 0, system = 0;
  for (const auto& s : c->sections) {
    const auto name = modules::split_name(s.key);
    std::optional<std::string> fmt;
    if (name.kind == "custom") {
      auto m = config::read<modules::CustomConfig>(s.value, s.key, w);
      if (!m || !m->exec) return false;
      fmt = m->format;
      ++customs;
    } else if (name.kind == "clock") {
      auto m = config::read<modules::ClockConfig>(s.value, s.key, w);
      if (!m) return false;
      fmt = m->format;
    } else if (name.kind == "battery") {
      if (!modules::detail::section_with_state_formats<modules::BatteryConfig>(*c, s.key, w)) return false;
      if (modules::detail::check_formats(*c, s.key, modules::battery_fields)) return false;
      ++power;
    } else if (name.kind == "backlight") {
      if (!modules::detail::section_with_state_formats<modules::BacklightConfig>(*c, s.key, w)) return false;
      if (modules::detail::check_formats(*c, s.key, {"", "percent", "icon"})) return false;
      ++power;
    } else if (name.kind == "cpu") {
      if (!modules::detail::section_with_state_formats<modules::CpuConfig>(*c, s.key, w)) return false;
      if (modules::detail::check_formats(*c, s.key, modules::cpu_fields, modules::is_core_field)) return false;
      ++system;
    } else if (name.kind == "memory") {
      if (!modules::detail::section_with_state_formats<modules::MemoryConfig>(*c, s.key, w)) return false;
      if (modules::detail::check_formats(*c, s.key, modules::memory_fields)) return false;
      ++system;
    } else if (name.kind == "temperature") {
      auto t = modules::detail::section_with_state_formats<modules::TemperatureConfig>(*c, s.key, w);
      if (!t || modules::detail::check_formats(*c, s.key, modules::temperature_fields)) return false;
      // hwmon-path-abs, input-filename and critical-threshold read as the config means them
      if (modules::temperature_source(*t).hwmon_path_abs != std::vector<std::string>{"/sys/devices/pci0000:00/0000:00:18.3/hwmon"} ||
          t->input_filename != "temp1_input" || t->critical_threshold != 90)
        return false;
      ++system;
    } else if (name.kind == "network") {
      auto n = modules::detail::section_with_state_formats<modules::NetworkConfig>(*c, s.key, w);
      if (!n || modules::detail::check_formats(*c, s.key, modules::network_fields) || n->min_length != 16 || n->interval != 5)
        return false;
      ++system;
    } else if (name.kind == "pulseaudio") {
      auto p = modules::detail::section_with_state_formats<modules::PulseaudioConfig>(*c, s.key, w);
      if (!p || modules::detail::check_formats(*c, s.key, modules::pulseaudio_fields) || p->scroll_step != 5 ||
          p->max_volume != 200 || p->format_source != "" || !p->on_click)
        return false;
      ++system;
    } else if (name.kind == "group") {
      if (!config::read<modules::GroupConfig>(s.value, s.key, w)) return false;
    }
    if (fmt && !format::Template::parse(*fmt)) return false;
  }
  return customs == 1 && power == 2 && system == 5 && w.empty();
}
static_assert(real_sections());

// evidence: witnesses (a format-<status> with an unknown field fails at load, naming the key)
constexpr bool bad_state_format() {
  std::vector<config::Diagnostic> w;
  auto c = config::load(R"({"modules-right": ["battery"], "battery": {"format-charging": "{capacty}%"}})", w);
  const auto e = c ? modules::detail::check_formats(*c, "battery", {"", "capacity"}) : std::nullopt;
  return e && e->message.starts_with("format-charging: battery: format: {capacty} is not available here");
}
static_assert(bad_state_format());

}  // namespace
