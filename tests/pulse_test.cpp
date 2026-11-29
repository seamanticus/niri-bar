// Compile-time checks of the pulse client against hand-built server frames, laid out per
// pipewire's module-protocol-pulse (pulse-server.c fill_sink_info / message.c). The
// encoder here is written separately from pulse::Writer so the two cannot share a mistake.

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "config/json.hpp"
#include "modules/pulseaudio.hpp"
#include "pulse/client.hpp"
#include "pulse/wire.hpp"

namespace {

using namespace nbar;
using Frame = std::vector<std::uint8_t>;

struct Server {
  Frame body;

  constexpr Server& raw32(std::uint32_t v) {
    for (int s = 24; s >= 0; s -= 8) body.push_back(static_cast<std::uint8_t>(v >> s));
    return *this;
  }
  constexpr Server& u32(std::uint32_t v) {
    body.push_back('L');
    return raw32(v);
  }
  constexpr Server& str(std::string_view s) {
    body.push_back('t');
    body.insert(body.end(), s.begin(), s.end());
    body.push_back(0);
    return *this;
  }
  constexpr Server& null() {
    body.push_back('N');
    return *this;
  }
  constexpr Server& boolean(bool b) {
    body.push_back(b ? '1' : '0');
    return *this;
  }
  constexpr Server& usec() {
    body.push_back('U');
    return raw32(0).raw32(0);
  }
  constexpr Server& sample_spec() {
    body.insert(body.end(), {'a', 3, 2});  // s16le, 2 channels
    return raw32(48000);
  }
  constexpr Server& channel_map() {
    body.insert(body.end(), {'m', 2, 1, 2});
    return *this;
  }
  constexpr Server& cvolume(std::span<const std::uint32_t> v) {
    body.insert(body.end(), {'v', static_cast<std::uint8_t>(v.size())});
    for (const auto x : v) raw32(x);
    return *this;
  }
  constexpr Server& volume() {
    body.push_back('V');
    return raw32(pulse::volume_norm);
  }
  constexpr Server& prop(std::string_view key, std::string_view value) {
    str(key).u32(static_cast<std::uint32_t>(value.size() + 1));
    body.push_back('x');
    raw32(static_cast<std::uint32_t>(value.size() + 1));
    body.insert(body.end(), value.begin(), value.end());
    body.push_back(0);
    return *this;
  }

  [[nodiscard]] constexpr Frame frame(std::uint32_t channel = pulse::control_channel) const {
    Frame f;
    const auto put = [&](std::uint32_t v) {
      for (int s = 24; s >= 0; s -= 8) f.push_back(static_cast<std::uint8_t>(v >> s));
    };
    put(static_cast<std::uint32_t>(body.size()));
    put(channel);
    put(0), put(0), put(0);
    f.insert(f.end(), body.begin(), body.end());
    return f;
  }
};

constexpr Server reply(std::uint32_t tag) { return Server{}.u32(pulse::command::reply).u32(tag); }

struct DeviceSpec {
  std::uint32_t index;
  std::string_view name;
  std::string_view monitor;
  std::span<const std::uint32_t> volume;
  bool muted;
  std::string_view port;  // empty: sent as a null string
  std::string_view form_factor;
  std::uint32_t ports;
};

constexpr Frame device_reply(std::uint32_t tag, const DeviceSpec& d) {
  auto s = reply(tag);
  s.u32(d.index).str(d.name).str("Some Device").sample_spec().channel_map().u32(7).cvolume(d.volume)
      .boolean(d.muted).u32(9).str(d.monitor).usec().str("PipeWire").u32(0x61);
  s.body.push_back('P');
  s.prop("device.api", "alsa");
  if (!d.form_factor.empty()) s.prop("device.form_factor", d.form_factor);
  s.prop("node.name", d.name);
  s.null();
  s.usec().volume().u32(0).u32(65537).u32(3).u32(d.ports);
  for (std::uint32_t i = 0; i < d.ports; ++i) s.str("analog-output-x").str("Port").u32(100).u32(2).null().u32(0);
  if (d.port.empty()) s.null();
  else s.str(d.port);
  s.body.insert(s.body.end(), {'B', 1, 'B', 1, 'P', 'N'});  // n_formats, one PCM format info: ignored
  return s.frame();
}

constexpr std::array<std::uint32_t, 2> stereo_50{0x8000, 0x8000};
constexpr std::array<std::uint32_t, 1> mono_30{19661};

constexpr DeviceSpec speakers{57, "alsa_output.pci-0000_c4_00.6.analog-stereo",
                              "alsa_output.pci-0000_c4_00.6.analog-stereo.monitor", stereo_50, false,
                              "analog-output-speaker", "internal", 2};
constexpr DeviceSpec mic{58, "alsa_input.pci-0000_c4_00.6.analog-stereo", "", mono_30, true, "", "", 0};
constexpr DeviceSpec headset{80, "bluez_output.AA_BB_CC_DD_EE_FF.1", "bluez_output.AA_BB_CC_DD_EE_FF.1.monitor",
                             stereo_50, false, "headset-output", "headset", 1};

constexpr std::array<std::uint8_t, pulse::cookie_size> zero_cookie{};

// Tags follow the request order: 0 auth, 1 client name, 2 subscribe, 3 sink, 4 source.
struct Session {
  pulse::Client client;
  Frame sent;
};

constexpr Session connected() {
  Session s;
  s.sent = s.client.start(zero_cookie);
  s.sent = s.client.receive(reply(0).u32(pulse::protocol_version).frame());
  s.sent = s.client.receive(reply(1).u32(12).frame());
  auto both = device_reply(3, speakers);
  const auto src = device_reply(4, mic);
  both.insert(both.end(), src.begin(), src.end());
  s.sent = s.client.receive(both);
  return s;
}

// Commands in a run of frames sent by the client, in order.
constexpr std::vector<std::uint32_t> commands(const Frame& out) {
  std::vector<std::uint32_t> cmds;
  std::size_t at = 0;
  while (at + pulse::descriptor_size <= out.size()) {
    const auto length = u32(out, at).value_or(0);
    cmds.push_back(u32(out, at + pulse::descriptor_size + 1).value_or(0xDEAD));
    at += pulse::descriptor_size + length;
  }
  return cmds;
}

// evidence: witnesses (the AUTH frame, byte for byte: descriptor, then 'L' cmd, 'L' tag, 'L' version, 'x' cookie)
constexpr bool auth_frame_exact() {
  pulse::Client c;
  const auto f = c.start(zero_cookie);
  constexpr std::array<std::uint8_t, 40> head{0x00, 0x00, 0x01, 0x14, 0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0,
                                              0,    0,    0,    0,    0,    0,    'L',  0,    0, 0, 8, 'L', 0, 0,
                                              0,    0,    'L',  0,    0,    0,    35,   'x',  0, 0, 1, 0};
  return f.size() == 20 + 0x114 && std::ranges::equal(std::span{f}.first(40), head);
}
static_assert(auth_frame_exact());

// evidence: witnesses (handshake order, device fields, Waybar's derived values)
constexpr bool handshake() {
  pulse::Client c;
  if (commands(c.start(zero_cookie)) != std::vector<std::uint32_t>{pulse::command::auth}) return false;
  if (commands(c.receive(reply(0).u32(pulse::protocol_version).frame())) !=
      std::vector<std::uint32_t>{pulse::command::set_client_name})
    return false;
  if (c.phase() != pulse::Phase::naming) return false;
  if (commands(c.receive(reply(1).u32(12).frame())) !=
      std::vector<std::uint32_t>{pulse::command::subscribe, pulse::command::get_sink_info,
                                 pulse::command::get_source_info})
    return false;
  return c.phase() == pulse::Phase::ready && !c.sink() && c.revision() == 0;
}
static_assert(handshake());

constexpr bool devices_read() {
  const auto s = connected();
  const auto& sink = s.client.sink();
  const auto& source = s.client.source();
  return s.client.phase() == pulse::Phase::ready && sink && source && s.client.revision() == 1 &&
         sink->index == 57 && sink->name == speakers.name && sink->description == "Some Device" &&
         sink->volume == std::vector<std::uint32_t>{0x8000, 0x8000} && !sink->muted &&
         sink->monitor == speakers.monitor && sink->port == "analog-output-speaker" && sink->form_factor == "internal" &&
         source->index == 58 && source->muted && source->port == "Unknown" && source->form_factor.empty() &&
         pulse::percent(sink->volume) == 50 && pulse::percent(source->volume) == 30 &&
         !pulse::is_bluetooth(*sink);
}
static_assert(devices_read());

// evidence: witnesses (a sink reply alone is not a revision; the source reply completes it)
constexpr bool settles_once() {
  pulse::Client c;
  (void)c.start(zero_cookie);
  (void)c.receive(reply(0).u32(pulse::protocol_version).frame());
  (void)c.receive(reply(1).u32(12).frame());
  (void)c.receive(device_reply(3, speakers));
  if (c.revision() != 0 || !c.sink()) return false;
  (void)c.receive(device_reply(4, mic));
  return c.revision() == 1 && c.source();
}
static_assert(settles_once());

// evidence: witnesses (byte-at-a-time delivery equals one read; audio-channel frames are skipped)
constexpr bool split_reads() {
  pulse::Client a, b;
  (void)a.start(zero_cookie), (void)b.start(zero_cookie);
  auto stream = Server{}.u32(1).frame(5);  // a frame on an audio channel
  for (const auto& f : {reply(0).u32(35).frame(), reply(1).u32(12).frame(), device_reply(3, speakers)})
    stream.insert(stream.end(), f.begin(), f.end());
  Frame out_a = a.receive(stream), out_b;
  for (const auto byte : stream) {
    const auto o = b.receive(std::span{&byte, 1});
    out_b.insert(out_b.end(), o.begin(), o.end());
  }
  return out_a == out_b && a.sink() == b.sink() && a.sink().has_value();
}
static_assert(split_reads());

// evidence: witnesses (events re-query only for sink/source/server; a new default replaces the old)
constexpr bool follows_default() {
  auto s = connected();
  const auto event = [](std::uint32_t e) {
    return Server{}.u32(pulse::command::subscribe_event).u32(0xFFFFFFFF).u32(e).u32(80).frame();
  };
  if (!commands(s.client.receive(event(0x0012))).empty()) return false;  // sink-input change: ignored
  if (commands(s.client.receive(event(0x0010))) !=
      std::vector<std::uint32_t>{pulse::command::get_sink_info, pulse::command::get_source_info})
    return false;
  (void)s.client.receive(device_reply(5, headset));
  (void)s.client.receive(device_reply(6, mic));  // unchanged: no new revision
  return s.client.sink()->index == 80 && pulse::is_bluetooth(*s.client.sink()) && s.client.revision() == 2;
}
static_assert(follows_default());

// evidence: witnesses (no default source is an error reply: the source goes away, the client stays up)
constexpr bool missing_source() {
  auto s = connected();
  (void)s.client.receive(
      Server{}.u32(pulse::command::subscribe_event).u32(0xFFFFFFFF).u32(0x0021).u32(58).frame());
  (void)s.client.receive(Server{}.u32(pulse::command::error).u32(6).u32(5).frame());
  return s.client.phase() == pulse::Phase::ready && !s.client.source() && s.client.sink();
}
static_assert(missing_source());

// evidence: witnesses (rejected: refused auth, old protocol, oversize frame, truncated device, wrong cookie size)
constexpr bool fails_on(std::vector<Frame> frames) {
  pulse::Client c;
  (void)c.start(zero_cookie);
  for (const auto& f : frames) (void)c.receive(f);
  return c.phase() == pulse::Phase::failed && !c.error().empty();
}
static_assert(fails_on({Server{}.u32(pulse::command::error).u32(0).u32(1).frame()}));
static_assert(fails_on({reply(0).u32(15).frame()}));
static_assert(fails_on({Frame{0x01, 0x00, 0x00, 0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}}));
constexpr bool truncated_device() {
  auto f = device_reply(3, speakers);
  f.resize(f.size() - 12);  // cut inside the active port name, then fix the length
  const auto len = static_cast<std::uint32_t>(f.size() - pulse::descriptor_size);
  f[2] = static_cast<std::uint8_t>(len >> 8), f[3] = static_cast<std::uint8_t>(len);
  return fails_on({reply(0).u32(35).frame(), reply(1).u32(12).frame(), f});
}
static_assert(truncated_device());
static_assert([] {
  pulse::Client c;
  return c.start(std::span{zero_cookie}.first(255)).empty() && c.phase() == pulse::Phase::failed;
}());

// evidence: witnesses (Waybar's step arithmetic: 0, 1, the cap, past the cap, below zero, channel imbalance)
static_assert(pulse::percent(std::array<std::uint32_t, 0>{}) == 0);
static_assert(pulse::percent(std::array<std::uint32_t, 1>{pulse::volume_norm}) == 100);
static_assert(pulse::percent(std::array<std::uint32_t, 1>{327}) == 0);   // 0.499 %
static_assert(pulse::percent(std::array<std::uint32_t, 1>{328}) == 1);   // 0.5005 %
static_assert(pulse::stepped(stereo_50, 5, 200) == std::vector<std::uint32_t>{0x8000 + 3277, 0x8000 + 3277});
static_assert(pulse::stepped(stereo_50, -5, 200) == std::vector<std::uint32_t>{0x8000 - 3277, 0x8000 - 3277});
static_assert(pulse::stepped(std::array<std::uint32_t, 1>{0x1'0000 * 198 / 100}, 5, 200) ==
              std::vector<std::uint32_t>{0x1'0000 * 198 / 100 + 1311});  // only the 2 % left
static_assert(pulse::stepped(std::array<std::uint32_t, 1>{0x2'0000}, 5, 200) == std::vector<std::uint32_t>{0x2'0000});
static_assert(pulse::stepped(std::array<std::uint32_t, 1>{1311}, -5, 200) == std::vector<std::uint32_t>{0});
static_assert(pulse::stepped(std::array<std::uint32_t, 1>{0}, -5, 200) == std::vector<std::uint32_t>{0});
static_assert(pulse::stepped(std::array<std::uint32_t, 2>{0x1000, 0x9000}, -10, 200) ==
              std::vector<std::uint32_t>{0, 0x9000 - 6554});

// evidence: witnesses (scroll and mute address the current sink by index)
constexpr bool scroll_and_mute() {
  auto s = connected();
  const auto vol = s.client.scroll(5, 200);
  const auto mute = s.client.toggle_mute();
  pulse::Reader v{std::span{vol}.subspan(pulse::descriptor_size)};
  pulse::Reader m{std::span{mute}.subspan(pulse::descriptor_size)};
  return v.u32() == pulse::command::set_sink_volume && v.u32() == 5 && v.u32() == 57 && v.string() == "" &&
         v.cvolume() == pulse::stepped(stereo_50, 5, 200) && m.u32() == pulse::command::set_sink_mute &&
         m.u32() == 6 && m.u32() == 57 && m.string() == "" && m.boolean() == true;
}
static_assert(scroll_and_mute());

// evidence: witnesses (port_kind: from the port, from the form factor, list order wins, case, none)
constexpr std::string_view kind_of(std::string_view port, std::string_view form_factor) {
  pulse::Device d;
  d.port = port;
  d.form_factor = form_factor;
  return pulse::port_kind(d);
}
static_assert(kind_of("analog-output-speaker", "internal") == "speaker");
static_assert(kind_of("Unknown", "headset") == "headset");
static_assert(kind_of("analog-output-headphones", "headset") == "headphone");  // headphone is listed first
static_assert(kind_of("HDMI-Output-1", "") == "hdmi");
static_assert(kind_of("Unknown", "").empty());

// The real config's pulseaudio section, icons shortened to letters so the checks read.
constexpr std::string_view pulse_section = R"j({
  "format": "{icon}{volume}{format_source}", "format-bluetooth": "{icon}  {volume}{format_source}",
  "format-bluetooth-muted": "BM{format_source}", "format-muted": "M{format_source}",
  "format-source": "", "format-source-muted": "",
  "format-icons": {"default": "D", "headphone": "H", "speaker": "S", "headset": "T"},
  "scroll-step": 5, "max-volume": 200})j";

constexpr modules::PulseaudioConfig pulse_cfg(const json::Value& section) {
  modules::PulseaudioConfig cfg;
  cfg.format = *section.find("format")->string();
  cfg.format_icons = *section.find("format-icons");
  cfg.format_source = *section.find("format-source")->string();
  cfg.format_source_muted = *section.find("format-source-muted")->string();
  return cfg;
}

// After the handshake: 3 sink, 4 source; then a change event and 5 sink, 6 source.
constexpr pulse::Client with(const DeviceSpec& sink, const DeviceSpec& source) {
  auto s = connected();
  (void)s.client.receive(Server{}.u32(pulse::command::subscribe_event).u32(0xFFFFFFFF).u32(0x0010).u32(1).frame());
  auto both = device_reply(5, sink);
  const auto src = device_reply(6, source);
  both.insert(both.end(), src.begin(), src.end());
  (void)s.client.receive(both);
  return s.client;
}

// evidence: witnesses (the real config: speakers 50 %, a muted mic gives an empty format-source)
constexpr bool pulse_label() {
  const auto section = *json::parse(pulse_section);
  const auto cfg = pulse_cfg(section);
  const auto c = connected().client;
  return modules::pulseaudio_text(c, cfg, section) == "S50" &&
         modules::pulseaudio_classes(c, cfg) == std::vector<std::string>{"source-muted"};
}
static_assert(pulse_label());

constexpr std::array<std::uint32_t, 2> stereo_25{0x4000, 0x4000};
constexpr DeviceSpec muted_headphones{57, "alsa_output.x", "alsa_output.x.monitor", stereo_25, true,
                                      "analog-output-headphones", "", 1};
constexpr DeviceSpec live_mic{58, "alsa_input.x", "", mono_30, false, "", "", 0};

// evidence: witnesses (muted: format-muted and classes; a bluetooth sink: format-bluetooth, its muted
// variant, and the fallback to format-muted when the bluetooth one is missing)
constexpr bool pulse_states() {
  const auto section = *json::parse(pulse_section);
  auto cfg = pulse_cfg(section);
  const auto muted = with(muted_headphones, live_mic);
  const auto bt = with(headset, live_mic);
  return modules::pulseaudio_text(muted, cfg, section) == "M" &&
         modules::pulseaudio_classes(muted, cfg) == std::vector<std::string>{"muted", "sink-muted"} &&
         modules::pulseaudio_text(bt, cfg, section) == "T  50" &&
         modules::pulseaudio_classes(bt, cfg) == std::vector<std::string>{"bluetooth"} &&
         modules::pulse_format(section, true, true, "", "x") == "BM{format_source}" &&
         modules::pulse_format(*json::parse(R"({"format-muted": "M"})"), true, true, "", "x") == "M" &&
         modules::pulse_format(*json::parse(R"({"format-low": "L"})"), false, false, "low", "x") == "L" &&
         modules::pulse_format(*json::parse("{}"), false, false, "low", "x") == "x";
}
static_assert(pulse_states());

// evidence: witnesses (Waybar's icon key order: sink-muted, sink, source, port kind-muted, port kind)
constexpr bool pulse_icons() {
  const auto c = with(muted_headphones, live_mic);
  const auto keys = modules::pulse_icon_keys(*c.sink(), c.source());
  const auto by_name = *json::parse(R"({"alsa_output.x": "N", "headphone-muted": "HM", "default": "D"})");
  const auto by_port = *json::parse(R"({"headphone-muted": "HM", "headphone": "H"})");
  return keys == std::vector<std::string>{"alsa_output.x-muted", "alsa_output.x", "alsa_input.x", "headphone-muted", "headphone"} &&
         modules::icon(by_name, 25, keys) == "N" && modules::icon(by_port, 25, keys) == "HM";
}
static_assert(pulse_icons());

// evidence: witnesses (the source format: {volume} and {source_desc}; default {volume}%)
constexpr bool source_format() {
  const auto section = *json::parse(R"({"format": "{volume} [{format_source}]", "format-source": "{volume} {source_desc}"})");
  modules::PulseaudioConfig cfg;
  cfg.format = "{volume} [{format_source}]";
  cfg.format_source = "{volume} {source_desc}";
  const auto c = with(speakers, live_mic);
  modules::PulseaudioConfig plain;
  plain.format = "{format_source}";
  return modules::pulseaudio_text(c, cfg, section) == "50 [30 Some Device]" &&
         modules::pulseaudio_text(c, plain, *json::parse("{}")) == "30%";
}
static_assert(source_format());

// evidence: witnesses (a muted source takes format-source-muted, a live one format-source)
constexpr bool source_muted_format() {
  modules::PulseaudioConfig cfg;
  cfg.format = "{format_source}";
  cfg.format_source = "on {volume}";
  cfg.format_source_muted = "off";
  const auto empty = *json::parse("{}");
  return modules::pulseaudio_text(connected().client, cfg, empty) == "off" &&
         modules::pulseaudio_text(with(speakers, live_mic), cfg, empty) == "on 30";
}
static_assert(source_muted_format());

// evidence: witnesses (no default sink: hidden)
static_assert(modules::pulseaudio_text(pulse::Client{}, {}, *json::parse("{}")).empty());

// evidence: witnesses (tooltip: the sink's description by default, tooltip-format with the label's fields)
constexpr bool pulse_tooltip() {
  const auto none = *json::parse("{}");
  const auto fmt = *json::parse(R"({"tooltip-format": "{desc}: {volume}%"})");
  modules::PulseaudioConfig cfg;
  const auto c = connected().client;
  return modules::pulseaudio_text(c, cfg, none, true) == "Some Device" &&
         modules::pulseaudio_text(c, cfg, fmt, true) == "Some Device: 50%";
}
static_assert(pulse_tooltip());

}  // namespace
