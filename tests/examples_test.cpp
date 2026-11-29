// Compile-time checks of the example bars in examples/: each config loads, every module
// section reads as its module config with formats that only use fields the module fills in,
// nothing warns, and each stylesheet parses without warnings. build() itself spawns processes
// and opens sockets, so this repeats its per-module checks rather than calling it.

#include <array>
#include <bit>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "config/bar.hpp"
#include "config/map.hpp"
#include "modules/bar.hpp"
#include "modules/clock.hpp"
#include "style/css.hpp"

namespace {

using namespace nbar;

template <std::size_t N>
constexpr std::string text_of(const unsigned char (&bytes)[N]) {
  std::string s;
  for (const auto b : bytes) s.push_back(std::bit_cast<char>(b));
  return s;
}

// Every module the config lists is defined (or a plain default) and checks out; returns false
// on the first error or warning.
constexpr bool config_ok(std::string_view text) {
  std::vector<config::Diagnostic> w;
  auto c = config::load(text, w);
  if (!c) return false;
  std::vector<std::string> listed;
  for (const auto* list : {&c->bar.modules_left, &c->bar.modules_center, &c->bar.modules_right})
    listed.insert(listed.end(), list->begin(), list->end());
  for (std::size_t i = 0; i < listed.size(); ++i) {
    const std::string key = listed[i];
    const auto name = modules::split_name(key);
    const auto fields = [&](std::span<const std::string_view> f, bool (*also)(std::string_view) = nullptr) {
      return !modules::detail::check_formats(*c, key, f, also);
    };
    bool ok = true;
    if (name.kind == "group") {
      auto g = modules::detail::section<modules::GroupConfig>(*c, key, w);
      ok = g.has_value();
      if (ok) listed.insert(listed.end(), g->modules.begin(), g->modules.end());
    } else if (name.kind == "niri/workspaces") {
      auto m = modules::detail::section<modules::WorkspacesConfig>(*c, key, w);
      ok = m && modules::detail::templ(*c, key, m->format, "{value}", {"", "value", "name", "index", "output", "icon"}, false);
    } else if (name.kind == "niri/window") {
      auto m = modules::detail::section<modules::WindowConfig>(*c, key, w);
      ok = m && modules::detail::templ(*c, key, m->format, "{title}", {"", "title", "app_id", "col", "max_col"}, false);
    } else if (name.kind == "niri/language") {
      auto m = modules::detail::section<modules::LanguageConfig>(*c, key, w);
      ok = m && modules::detail::templ(*c, key, m->format, "{}", {"", "long", "short", "shortDescription", "variant"}, false);
    } else if (name.kind == "clock") {
      auto m = modules::detail::section<modules::ClockConfig>(*c, key, w);
      ok = m && modules::detail::templ(*c, key, m->format, "{:%H:%M}", {}, true);
      if (ok && m->tooltip_format.string())
        ok = modules::detail::templ(*c, key, *m->tooltip_format.string(), "", std::initializer_list<std::string_view>{"calendar"}, true)
                 .has_value();
      if (ok && m->calendar.object()) {
        auto cal = config::read<modules::CalendarConfig>(m->calendar, key + ".calendar", w);
        ok = cal && modules::calendar_options(*cal);
      }
      if (ok && m->actions.object())
        for (const auto& [input, action] : *m->actions.object())
          ok = ok && action.string() && (*action.string() == "mode" || action.string()->starts_with("shift_"));
    } else if (name.kind == "custom") {
      auto m = modules::detail::section<modules::CustomConfig>(*c, key, w);
      ok = m && m->exec && modules::detail::templ(*c, key, m->format, "{}", {"", "text", "icon", "alt", "percentage"}, false);
    } else if (name.kind == "battery") {
      ok = modules::detail::section_with_state_formats<modules::BatteryConfig>(*c, key, w) && fields(modules::battery_fields);
    } else if (name.kind == "backlight") {
      constexpr std::string_view f[] = {"", "percent", "icon"};
      ok = modules::detail::section_with_state_formats<modules::BacklightConfig>(*c, key, w) && fields(f);
    } else if (name.kind == "cpu") {
      ok = modules::detail::section_with_state_formats<modules::CpuConfig>(*c, key, w) &&
           fields(modules::cpu_fields, modules::is_core_field);
    } else if (name.kind == "memory") {
      ok = modules::detail::section_with_state_formats<modules::MemoryConfig>(*c, key, w) && fields(modules::memory_fields);
    } else if (name.kind == "temperature") {
      ok = modules::detail::section_with_state_formats<modules::TemperatureConfig>(*c, key, w) &&
           fields(modules::temperature_fields);
    } else if (name.kind == "network") {
      ok = modules::detail::section_with_state_formats<modules::NetworkConfig>(*c, key, w) && fields(modules::network_fields);
    } else if (name.kind == "pulseaudio") {
      auto m = modules::detail::section_with_state_formats<modules::PulseaudioConfig>(*c, key, w);
      ok = m && fields(modules::pulseaudio_fields);
      for (const auto* f : {&m->format_source, &m->format_source_muted})
        ok = ok && modules::detail::templ(*c, key, *f, "{volume}%", std::span{modules::source_fields}, false);
    } else {
      return false;  // a module this bar does not have
    }
    if (!ok) return false;
  }
  return w.empty();
}

constexpr bool style_ok(std::string_view text) {
  std::vector<style::Diagnostic> w;
  return style::parse(text, w).has_value() && w.empty();
}

}  // namespace

// The examples, embedded. One block per example: config then style.
namespace {

constexpr unsigned char brutalist_config[] = {
#embed "../examples/brutalist/config.jsonc"
};
constexpr unsigned char brutalist_style[] = {
#embed "../examples/brutalist/style.css"
};
constexpr unsigned char synthwave_config[] = {
#embed "../examples/synthwave/config.jsonc"
};
constexpr unsigned char synthwave_style[] = {
#embed "../examples/synthwave/style.css"
};
constexpr unsigned char paper_config[] = {
#embed "../examples/paper/config.jsonc"
};
constexpr unsigned char paper_style[] = {
#embed "../examples/paper/style.css"
};
constexpr unsigned char terminal_config[] = {
#embed "../examples/terminal/config.jsonc"
};
constexpr unsigned char terminal_style[] = {
#embed "../examples/terminal/style.css"
};
constexpr unsigned char aurora_config[] = {
#embed "../examples/aurora/config.jsonc"
};
constexpr unsigned char aurora_style[] = {
#embed "../examples/aurora/style.css"
};
constexpr unsigned char tide_config[] = {
#embed "../examples/tide/config.jsonc"
};
constexpr unsigned char tide_style[] = {
#embed "../examples/tide/style.css"
};

// evidence: witnesses (each example bar, config and style, as the user would install it)
static_assert(config_ok(text_of(brutalist_config)) && style_ok(text_of(brutalist_style)));
static_assert(config_ok(text_of(synthwave_config)) && style_ok(text_of(synthwave_style)));
static_assert(config_ok(text_of(paper_config)) && style_ok(text_of(paper_style)));
static_assert(config_ok(text_of(terminal_config)) && style_ok(text_of(terminal_style)));
static_assert(config_ok(text_of(aurora_config)) && style_ok(text_of(aurora_style)));
static_assert(config_ok(text_of(tide_config)) && style_ok(text_of(tide_style)));

// evidence: witnesses (the checker rejects what build() rejects: an unknown module, an unknown
// field, a warning, an unsupported CSS property)
static_assert(!config_ok(R"({"modules-left": ["tray"]})"));
static_assert(!config_ok(R"({"modules-left": ["cpu"], "cpu": {"format": "{usge}"}})"));
static_assert(!config_ok(R"({"modules-left": ["cpu"], "cpu": {"formatt": "{usage}"}})"));
static_assert(!config_ok(R"({"modules-left": ["group/g"], "group/g": {"modules": ["memory"]}, "memory": {"format-warning": "{nope}"}})"));
static_assert(config_ok(R"({"modules-left": ["group/g"], "group/g": {"modules": ["memory"]}})"));
static_assert(!style_ok("label { opacity: 0.5; }"));

}  // namespace
