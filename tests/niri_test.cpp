// Compile-time checks of the niri state, the xkb registry reader and the three niri modules.
// Event lines follow niri's IPC (niri-ipc's Event, serialised as one JSON object per line).

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "format.hpp"
#include "modules/niri.hpp"
#include "niri/state.hpp"
#include "niri/xkb.hpp"
#include "text/markup.hpp"

namespace {

using namespace nbar;
using niri::Applied;

// Two outputs: DP-1 has workspaces 1 (focused, window 10) and 2 (named "chat", empty);
// eDP-1 has workspace 3 (active there, window 20).
constexpr std::string_view workspaces_changed =
    R"j({"WorkspacesChanged":{"workspaces":[)j"
    R"j({"id":3,"idx":1,"name":null,"output":"eDP-1","is_urgent":false,"is_active":true,"is_focused":false,"active_window_id":20},)j"
    R"j({"id":2,"idx":2,"name":"chat","output":"DP-1","is_urgent":false,"is_active":false,"is_focused":false,"active_window_id":null},)j"
    R"j({"id":1,"idx":1,"name":null,"output":"DP-1","is_urgent":false,"is_active":true,"is_focused":true,"active_window_id":10}]}})j";
constexpr std::string_view windows_changed =
    R"j({"WindowsChanged":{"windows":[)j"
    R"j({"id":10,"title":"vim","app_id":"foot","pid":1,"workspace_id":1,"is_focused":true,"is_floating":false,"is_urgent":false,)j"
    R"j("layout":{"pos_in_scrolling_layout":[1,1],"tile_size":[1.0,1.0],"window_size":[1,1],"tile_pos_in_workspace_view":null,"window_offset_in_tile":[0.0,0.0]}},)j"
    R"j({"id":11,"title":"htop","app_id":"foot","pid":2,"workspace_id":1,"is_focused":false,"is_floating":false,"is_urgent":false,)j"
    R"j("layout":{"pos_in_scrolling_layout":[2,1]}},)j"
    R"j({"id":20,"title":"Firefox","app_id":"firefox","pid":3,"workspace_id":3,"is_focused":false,"is_floating":true,"is_urgent":false,)j"
    R"j("layout":{"pos_in_scrolling_layout":null}}]}})j";
constexpr std::string_view layouts_changed =
    R"j({"KeyboardLayoutsChanged":{"keyboard_layouts":{"names":["English (US)","Portuguese (Brazil)"],"current_idx":0}}})j";

constexpr niri::State started() {
  niri::State s;
  for (const auto line : {workspaces_changed, windows_changed, layouts_changed})
    if (niri::apply(s, line) != Applied::changed) std::terminate();
  return s;
}

// evidence: witnesses (initial events: sorted by output then idx, nulls, columns)
constexpr bool initial() {
  const auto s = started();
  const auto& w = s.workspaces;
  return w.size() == 3 && w[0].output == "DP-1" && w[0].idx == 1 && w[1].name == "chat" && !w[1].active_window &&
         w[2].output == "eDP-1" && w[0].active_window == 10 && s.windows.size() == 3 && s.window(11)->column == 2 &&
         s.window(20)->column == 0 && *s.current_layout() == "English (US)";
}
static_assert(initial());

constexpr niri::State after(std::vector<std::string_view> lines) {
  auto s = started();
  for (const auto l : lines) (void)niri::apply(s, l);
  return s;
}

// evidence: witnesses (activation: per output, focus moves only when focused is true)
constexpr bool activation() {
  const auto s = after({R"j({"WorkspaceActivated":{"id":2,"focused":true}})j"});
  const auto t = after({R"j({"WorkspaceActivated":{"id":2,"focused":false}})j"});
  return s.workspaces[1].active && s.workspaces[1].focused && !s.workspaces[0].active && !s.workspaces[0].focused &&
         s.workspaces[2].active /* other output untouched */ && t.workspaces[1].active && !t.workspaces[1].focused &&
         t.workspaces[0].focused;
}
static_assert(activation());

// evidence: witnesses (window events: open, change, focus, close, layout, active window, urgency)
constexpr bool window_events() {
  const auto s = after({R"j({"WindowOpenedOrChanged":{"window":{"id":12,"title":"new","app_id":null,"workspace_id":1,"is_focused":true,"layout":{"pos_in_scrolling_layout":[3,1]}}}})j",
                        R"j({"WindowOpenedOrChanged":{"window":{"id":10,"title":"vim2","app_id":"foot","workspace_id":1,"is_focused":false}}})j",
                        R"j({"WindowClosed":{"id":11}})j", R"j({"WindowLayoutsChanged":{"changes":[[12,{"pos_in_scrolling_layout":[2,1]}]]}})j",
                        R"j({"WorkspaceActiveWindowChanged":{"workspace_id":1,"active_window_id":12}})j",
                        R"j({"WorkspaceUrgencyChanged":{"id":2,"urgent":true}})j"});
  return s.windows.size() == 3 && s.window(12)->focused && s.window(12)->app_id.empty() && s.window(12)->column == 2 &&
         s.window(10)->title == "vim2" && !s.window(10)->focused && !s.window(11) && s.workspaces[0].active_window == 12 &&
         s.workspaces[1].urgent;
}
static_assert(window_events());

// evidence: witnesses (focus to nothing; layout switch; unknown and reply lines change nothing)
constexpr bool misc_events() {
  auto s = started();
  return niri::apply(s, R"j({"WindowFocusChanged":{"id":null}})j") == Applied::changed && !s.window(10)->focused &&
         niri::apply(s, R"j({"KeyboardLayoutSwitched":{"idx":1}})j") == Applied::changed &&
         *s.current_layout() == "Portuguese (Brazil)" &&
         niri::apply(s, R"j({"KeyboardLayoutSwitched":{"idx":1}})j") == Applied::unchanged &&
         niri::apply(s, R"j({"Ok":"Handled"})j") == Applied::unchanged &&
         niri::apply(s, R"j({"OverviewOpenedOrClosed":{"is_open":true}})j") == Applied::unchanged &&
         niri::apply(s, R"j({"WorkspaceActivated":{"id":99,"focused":true}})j") == Applied::unchanged;
}
static_assert(misc_events());

// evidence: witnesses (malformed: not JSON, two members, missing id, wrong type; the state is kept)
constexpr bool malformed() {
  auto s = started();
  const auto before = s;
  for (const auto l : {std::string_view{"nope"}, std::string_view{R"j({"A":{},"B":{}})j"},
                       std::string_view{R"j({"WindowClosed":{}})j"}, std::string_view{R"j({"WorkspacesChanged":{"workspaces":[{"idx":1}]}})j"},
                       std::string_view{R"j({"KeyboardLayoutSwitched":{"idx":-1}})j"}, std::string_view{R"j({"WindowsChanged":[]})j"}})
    if (niri::apply(s, l) != Applied::malformed) return false;
  return s == before;
}
static_assert(malformed());

constexpr std::string_view registry_xml = R"j(<?xml version="1.0"?>
<!DOCTYPE xkbConfigRegistry SYSTEM "xkb.dtd">
<xkbConfigRegistry version="1.1">
  <modelList><model><configItem><name>pc105</name><description>Generic 105-key PC</description></configItem></model></modelList>
  <layoutList>
    <layout>
      <configItem>
        <name>us</name>
        <!-- Keyboard indicator for English layouts -->
        <shortDescription>en</shortDescription>
        <description>English (US)</description>
        <languageList><iso639Id>eng</iso639Id></languageList>
      </configItem>
      <variantList>
        <variant><configItem><name>intl</name><description>English (US, intl., with dead keys)</description></configItem></variant>
        <variant><configItem><name>chr</name><shortDescription>chr</shortDescription><description>Cherokee</description></configItem></variant>
      </variantList>
    </layout>
    <layout><configItem><name>br</name><shortDescription>pt</shortDescription><description>Portuguese (Brazil)</description></configItem></layout>
    <layout><configItem><name>x</name><description>A &amp; B &lt;test&gt;</description></configItem></layout>
  </layoutList>
</xkbConfigRegistry>
)j";

// evidence: witnesses (layouts, variants inheriting the brief, models and nested lists ignored, entities)
constexpr bool registry() {
  const auto r = niri::parse_registry(registry_xml);
  return r.size() == 5 && r[0] == niri::Layout{"English (US)", "us", "", "en"} &&
         r[1] == niri::Layout{"English (US, intl., with dead keys)", "us", "intl", "en"} &&
         r[2] == niri::Layout{"Cherokee", "us", "chr", "chr"} && r[3].brief == "pt" &&
         r[4].description == "A & B <test>" && niri::find_layout(r, "Portuguese (Brazil)")->name == "br" &&
         !niri::find_layout(r, "Klingon");
}
static_assert(registry());
// evidence: witnesses (truncated or mismatched markup ends the scan without failing)
static_assert(niri::parse_registry("<a><layout><configItem><name>us</name><description>E</description></configItem></layout>"
                                   "<layout><configItem><nam").size() == 1);
static_assert(niri::parse_registry("<a></b><layout><configItem><name>us</name></configItem></layout>").empty());

constexpr format::Template templ(std::string_view f) { return *format::Template::parse(f); }

// evidence: witnesses (buttons per output, classes, names, order; all-outputs)
constexpr bool buttons() {
  const auto s = started();
  modules::WorkspacesConfig cfg;
  const auto dp = modules::workspace_buttons(s, cfg, templ("{value}"), "DP-1");
  cfg.all_outputs = true;
  const auto all = modules::workspace_buttons(s, cfg, templ("{index}:{output}"), "eDP-1");
  return dp.size() == 2 && dp[0].id == 1 && dp[0].css_id == "niri-workspace-1" && dp[0].text == "1" &&
         dp[0].classes == std::vector<std::string>{"focused", "active", "current_output"} &&
         dp[1].css_id == "niri-workspace-chat" && dp[1].classes == std::vector<std::string>{"empty", "current_output"} &&
         all.size() == 3 && all[0].text == "1:DP-1" && all[2].classes == std::vector<std::string>{"active", "current_output"} &&
         all[0].classes == std::vector<std::string>{"focused", "active"};
}
static_assert(buttons());

// evidence: witnesses (icon precedence: state, then name, index, default, else the value)
constexpr bool workspace_icons() {
  const auto s = started();
  const auto icons = *json::parse(R"j({"focused": "F", "chat": "C", "default": "D"})j");
  const auto by_index = *json::parse(R"j({"1": "one"})j");
  return modules::workspace_icon(icons, s.workspaces[0], "1") == "F" &&
         modules::workspace_icon(icons, s.workspaces[1], "chat") == "C" &&
         modules::workspace_icon(icons, s.workspaces[2], "1") == "D" &&
         modules::workspace_icon(by_index, s.workspaces[2], "1") == "one" &&
         modules::workspace_icon(*json::parse("false"), s.workspaces[0], "1") == "1";
}
static_assert(workspace_icons());

// evidence: witnesses (separate-outputs: each bar its own output's window; otherwise the focused one)
constexpr bool window_title() {
  const auto s = started();
  modules::WindowConfig cfg;
  const auto fmt = templ(" {} ");
  const auto on_edp = modules::window_view(s, cfg, fmt, "eDP-1");
  cfg.separate_outputs = true;
  const auto own_edp = modules::window_view(s, cfg, fmt, "eDP-1");
  const auto own_dp = modules::window_view(s, cfg, templ("{app_id} {col}/{max_col}"), "DP-1");
  return on_edp.text == " vim " && own_edp.text == " Firefox " &&
         own_edp.bar_classes == std::vector<std::string>{"solo"} && own_dp.text == "foot 1/2" && own_dp.bar_classes.empty();
}
static_assert(window_title());

// evidence: witnesses (no window: hidden with the empty class, unless show-empty)
constexpr bool empty_workspace() {
  const auto s = after({R"j({"WorkspaceActivated":{"id":2,"focused":true}})j"});
  modules::WindowConfig cfg;
  cfg.separate_outputs = true;
  const auto hidden = modules::window_view(s, cfg, templ("{title}"), "DP-1");
  cfg.show_empty = true;
  const auto shown = modules::window_view(s, cfg, templ("[{title}]"), "DP-1");
  return hidden.text.empty() && hidden.bar_classes == std::vector<std::string>{"empty"} && shown.text == "[]";
}
static_assert(empty_workspace());

// evidence: witnesses (the real config's language format, drawn uppercase; each field; unknown layout; no layouts)
constexpr bool language() {
  const auto s = started();
  const auto r = niri::parse_registry(registry_xml);
  const auto other = after({R"j({"KeyboardLayoutSwitched":{"idx":1}})j"});
  auto unknown = started();
  (void)niri::apply(unknown, R"j({"KeyboardLayoutsChanged":{"keyboard_layouts":{"names":["Klingon"],"current_idx":0}}})j");
  // The real config's format: markup out, and drawn as "EN".
  const auto real = modules::language_text(s, r, templ("<span text_transform='uppercase'>{shortDescription}</span>"));
  return real == "<span text_transform='uppercase'>en</span>" && markup::plain(*markup::parse(real)) == "EN" &&
         modules::language_text(other, r, templ(" {short} {long} ")) == "br Portuguese (Brazil)" &&
         modules::language_text(s, r, templ("{}")) == "English (US)" &&
         modules::language_text(unknown, r, templ("{}")) == "Klingon" &&
         modules::language_text(unknown, r, templ("{short}")).empty() &&
         modules::language_text(niri::State{}, r, templ("{}")).empty();
}
static_assert(language());

// evidence: witnesses (a title with markup characters is escaped: shown literally, label intact)
constexpr bool escaped_title() {
  auto s = started();
  (void)niri::apply(s, R"j({"WindowOpenedOrChanged":{"window":{"id":10,"title":"a <b> & c","app_id":"foot","workspace_id":1,"is_focused":true}}})j");
  modules::WindowConfig cfg;
  const auto v = modules::window_view(s, cfg, templ("<i>{title}</i>"), "DP-1");
  const auto r = markup::parse(v.text);
  return v.text == "<i>a &lt;b&gt; &amp; c</i>" && r && markup::plain(*r) == "a <b> & c" && r->front().attrs.italic == true;
}
static_assert(escaped_title());

}  // namespace
