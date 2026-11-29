#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "config/json.hpp"
#include "format.hpp"
#include "modules/modules.hpp"
#include "modules/power.hpp"
#include "pulse/client.hpp"

// The pulseaudio module, from the default sink and source the pulse client keeps, as Waybar's
// pulseaudio.cpp shows them.
namespace nbar::modules {

struct PulseaudioConfig : LabelKeys {
  std::optional<std::int32_t> scroll_step;  // percent per scroll step; Waybar's default 1
  std::optional<std::int32_t> max_volume;   // percent; Waybar's default 100
  json::Value states;
  std::optional<std::string> format_source, format_source_muted;
};

inline constexpr std::string_view pulseaudio_fields[] = {"",       "volume",      "icon", "desc", "format_source",
                                                         "source_volume", "source_desc"};
inline constexpr std::string_view source_fields[] = {"", "volume", "source_desc"};

// Waybar's getPulseIcon: the icon keys to try, in order.
[[nodiscard]] constexpr std::vector<std::string> pulse_icon_keys(const pulse::Device& sink,
                                                                 const std::optional<pulse::Device>& source) {
  std::vector<std::string> keys;
  if (sink.muted) keys.push_back(sink.name + "-muted");
  keys.push_back(sink.name);
  if (source) keys.push_back(source->name);
  if (const auto kind = pulse::port_kind(sink); !kind.empty()) {
    if (sink.muted) keys.push_back(std::string{kind} + "-muted");
    keys.emplace_back(kind);
  }
  return keys;
}

// Which key names the format: format[-bluetooth][-muted][-<state>], falling back the way
// Waybar does (a muted bluetooth sink without format-bluetooth-muted uses format-muted).
[[nodiscard]] constexpr std::string pulse_format(const json::Value& section, bool bluetooth, bool muted,
                                                 std::string_view state, std::string_view fallback) {
  const auto has = [&](const std::string& k) {
    const auto* v = section.find(k);
    return v && v->string();
  };
  std::string name = bluetooth ? "format-bluetooth" : "format";
  if (muted) {
    if (bluetooth && !has(name + "-muted")) name = "format";
    name += "-muted";
  }
  if (!state.empty())
    if (const auto with_state = name + "-" + std::string{state}; has(with_state)) return *section.find(with_state)->string();
  if (has(name)) return *section.find(name)->string();
  return std::string{fallback};
}

[[nodiscard]] constexpr std::string one_line(std::string_view s) {
  std::string out;
  for (const char c : s) out.push_back(c == '\n' || c == '\r' ? ' ' : c);
  return out;
}

// The label; empty (hidden) without a default sink.
[[nodiscard]] constexpr std::string pulseaudio_text(const pulse::Client& c, const PulseaudioConfig& cfg,
                                                    const json::Value& section, bool tooltip = false) {
  const auto& sink = c.sink();
  if (!sink) return {};
  const auto& source = c.source();
  const auto volume = pulse::percent(sink->volume);
  const auto source_volume = source ? pulse::percent(source->volume) : 0;
  const auto state = state_of(cfg.states, volume, true);
  // Waybar's tooltip: tooltip-format with the label's fields, else the sink's description.
  const auto chosen = tooltip ? tooltip_base(section, "")
                              : pulse_format(section, pulse::is_bluetooth(*sink), sink->muted, state, cfg.format.value_or("{volume}%"));
  const std::string sink_desc = markup::escape(one_line(sink->description)),
                    source_desc = source ? markup::escape(one_line(source->description)) : "";
  if (tooltip && chosen.empty()) return sink_desc;
  const auto tpl = format::Template::parse(chosen);
  if (!tpl || chosen.empty()) return {};
  const bool source_muted = source && source->muted;
  const auto source_tpl = format::Template::parse(
      (source_muted ? cfg.format_source_muted : cfg.format_source).value_or("{volume}%"));
  const auto num = [](std::int64_t v) { return *json::Number::make(v, 0); };
  const auto no_time = [](const std::string&) { return std::string{}; };
  const std::string formatted_source =
      source_tpl ? source_tpl->render(
                       [&](std::string_view f) -> format::Arg {
                         if (f == "source_desc") return source_desc;
                         return num(source_volume);  // {} and {volume}
                       },
                       no_time)
                 : std::string{};
  const auto ic = icon(cfg.format_icons, volume, pulse_icon_keys(*sink, source));
  return (tpl->render(
      [&](std::string_view f) -> format::Arg {
        if (f == "icon") return ic;
        if (f == "desc") return sink_desc;
        if (f == "format_source") return formatted_source;
        if (f == "source_volume") return num(source_volume);
        if (f == "source_desc") return source_desc;
        return num(volume);  // {} and {volume}
      },
      no_time));
}

[[nodiscard]] constexpr std::vector<std::string> pulseaudio_classes(const pulse::Client& c, const PulseaudioConfig& cfg) {
  std::vector<std::string> out;
  const auto& sink = c.sink();
  if (!sink) return out;
  if (pulse::is_bluetooth(*sink)) out.emplace_back("bluetooth");
  if (sink->muted) out.emplace_back("muted"), out.emplace_back("sink-muted");
  if (c.source() && c.source()->muted) out.emplace_back("source-muted");
  if (auto s = state_of(cfg.states, pulse::percent(sink->volume), true); !s.empty()) out.push_back(std::move(s));
  return out;
}

}  // namespace nbar::modules
