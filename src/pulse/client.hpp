#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bytes.hpp"
#include "pulse/wire.hpp"

// The default output and input as the volume module needs them, kept current through
// subscription events. No I/O here: bytes from the socket go in, bytes to send come out.
namespace nbar::pulse {

inline constexpr std::uint32_t volume_norm = 0x10000;  // 100 %
inline constexpr std::uint32_t volume_max = 0x7FFFFFFF;
inline constexpr std::uint32_t protocol_version = 35;  // what libpulse sends; reply layouts depend on it

struct Device {
  std::uint32_t index = no_index;
  std::string name;
  std::string description;
  std::vector<std::uint32_t> volume;  // per channel
  bool muted = false;
  std::string monitor;  // a sink's monitor source, or the sink a source monitors
  std::string port;     // active port, "Unknown" when there is none (as in Waybar)
  std::string form_factor;
  friend constexpr bool operator==(const Device&, const Device&) = default;
};

// Average over channels in percent, rounded half up (Waybar: round(avg / norm * 100)).
[[nodiscard]] constexpr int percent(std::span<const std::uint32_t> volume) {
  if (volume.empty()) return 0;
  std::uint64_t sum = 0;
  for (const auto v : volume) sum += v;
  const std::uint64_t avg = sum / volume.size();
  return static_cast<int>((avg * 100 + volume_norm / 2) / volume_norm);
}

// Waybar's scroll step: every channel moves by the same amount, never past max_percent
// upwards or below zero.
[[nodiscard]] constexpr std::vector<std::uint32_t> stepped(std::span<const std::uint32_t> volume, int step,
                                                           int max_percent) {
  std::vector<std::uint32_t> out(volume.begin(), volume.end());
  const int now = percent(volume);
  const auto ticks = [](int pct) { return static_cast<std::uint32_t>((std::int64_t{pct} * volume_norm + 50) / 100); };
  if (step > 0 && now < max_percent) {
    const auto change = ticks(std::min(step, max_percent - now));
    for (auto& v : out) v = static_cast<std::uint32_t>(std::min<std::uint64_t>(std::uint64_t{v} + change, volume_max));
  } else if (step < 0 && now > 0) {
    const auto change = ticks(std::min(-step, now));
    for (auto& v : out) v = v > change ? v - change : 0;
  }
  return out;
}

// Sink and source info share one layout up to the active port: the monitor field differs
// in meaning only. Fields past the active port are ignored. version is the negotiated one.
[[nodiscard]] constexpr std::optional<Device> read_device(Reader& r, std::uint32_t version) {
  Device d;
  const auto index = r.u32();
  auto name = r.string();
  auto description = r.string();
  if (!index || !name || !description || !r.sample_spec() || !r.channel_map() || !r.u32()) return std::nullopt;
  auto volume = r.cvolume();
  const auto muted = r.boolean();
  if (!volume || !muted || !r.u32()) return std::nullopt;
  auto monitor = r.string();
  if (!monitor || !r.usec() || !r.string() || !r.u32()) return std::nullopt;  // latency, driver, flags
  auto props = r.proplist();
  if (!props || !r.usec() || !r.volume() || !r.u32() || !r.u32() || !r.u32()) return std::nullopt;
  const auto ports = r.u32();
  if (!ports) return std::nullopt;
  for (std::uint32_t i = 0; i < *ports; ++i) {
    if (!r.string() || !r.string() || !r.u32()) return std::nullopt;  // name, description, priority
    if (version >= 24 && !r.u32()) return std::nullopt;               // available
    if (version >= 34 && (!r.string() || !r.u32())) return std::nullopt;  // availability group, type
  }
  auto port = r.string();
  if (!port) return std::nullopt;

  d.index = *index;
  d.name = std::move(*name);
  d.description = std::move(*description);
  d.volume = std::move(*volume);
  d.muted = *muted;
  d.monitor = std::move(*monitor);
  d.port = port->empty() ? "Unknown" : std::move(*port);
  for (auto& [key, value] : *props)
    if (key == "device.form_factor") d.form_factor = std::move(value);
  return d;
}

// Waybar's test: PipeWire names a bluetooth sink's monitor after its a2dp profile or bluez node.
[[nodiscard]] constexpr bool is_bluetooth(const Device& sink) {
  const std::string_view m = sink.monitor;
  return m.contains("a2dp_sink") || m.contains("a2dp-sink") || m.contains("bluez");
}

// The format-icons key for a device: the first of Waybar's port kinds found in its
// lowercased active port name followed by its form factor; empty when none is.
[[nodiscard]] constexpr std::string_view port_kind(const Device& d) {
  constexpr std::string_view kinds[] = {"headphone", "speaker", "hdmi",     "headset", "hands-free",
                                        "portable",  "car",     "hifi",     "phone"};
  std::string hay = d.port + d.form_factor;
  for (auto& c : hay)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  for (const auto k : kinds)
    if (std::string_view{hay}.contains(k)) return k;
  return {};
}

enum class Phase : std::uint8_t { authorizing, naming, ready, failed };

class Client {
 public:
  // The first frames to send: AUTH then nothing else until the server answers. Pass the
  // ~/.config/pulse/cookie bytes, or 256 zero bytes (pipewire-pulse does not check them).
  [[nodiscard]] constexpr std::vector<std::uint8_t> start(Bytes cookie) {
    if (cookie.size() != cookie_size) return fail("cookie must be 256 bytes");
    return request(Request::auth, Writer{command::auth, next_tag_}.u32(protocol_version).arbitrary(cookie));
  }

  // Consumes bytes read from the socket, in any split; returns the frames to send in reply.
  [[nodiscard]] constexpr std::vector<std::uint8_t> receive(Bytes data) {
    std::vector<std::uint8_t> out;
    in_.insert(in_.end(), data.begin(), data.end());
    std::size_t at = 0;
    while (phase_ != Phase::failed && in_.size() - at >= descriptor_size) {
      const Bytes head{in_.data() + at, descriptor_size};
      const auto length = nbar::u32(head, 0).value_or(0);
      const auto channel = nbar::u32(head, 4).value_or(0);
      if (length > max_frame) {
        append(out, fail("frame too large"));
        break;
      }
      if (in_.size() - at - descriptor_size < length) break;
      if (channel == control_channel) append(out, packet(Bytes{in_.data() + at + descriptor_size, length}));
      at += descriptor_size + length;
    }
    in_.erase(in_.begin(), in_.begin() + static_cast<std::ptrdiff_t>(at));
    return out;
  }

  [[nodiscard]] constexpr Phase phase() const { return phase_; }
  [[nodiscard]] constexpr std::string_view error() const { return error_; }
  [[nodiscard]] constexpr const std::optional<Device>& sink() const { return sink_; }
  [[nodiscard]] constexpr const std::optional<Device>& source() const { return source_; }
  // Bumped when sink() or source() changed and no device query is still unanswered, so a
  // redraw never shows one device updated and the other not yet.
  [[nodiscard]] constexpr std::uint64_t revision() const { return revision_; }

  // Empty when there is no default sink yet.
  [[nodiscard]] constexpr std::vector<std::uint8_t> scroll(int step, int max_percent) {
    if (phase_ != Phase::ready || !sink_) return {};
    return request(Request::ack, Writer{command::set_sink_volume, next_tag_}
                                     .u32(sink_->index)
                                     .null_string()
                                     .cvolume(stepped(sink_->volume, step, max_percent)));
  }
  [[nodiscard]] constexpr std::vector<std::uint8_t> toggle_mute() {
    if (phase_ != Phase::ready || !sink_) return {};
    return request(Request::ack,
                   Writer{command::set_sink_mute, next_tag_}.u32(sink_->index).null_string().boolean(!sink_->muted));
  }

 private:
  enum class Request : std::uint8_t { auth, name, subscribe, sink, source, ack };

  static constexpr std::uint32_t mask_sink = 0x0001, mask_source = 0x0002, mask_server = 0x0080;
  static constexpr std::uint32_t facility_mask = 0x000F, facility_sink = 0, facility_source = 1, facility_server = 7;

  static constexpr void append(std::vector<std::uint8_t>& out, const std::vector<std::uint8_t>& more) {
    out.insert(out.end(), more.begin(), more.end());
  }

  constexpr std::vector<std::uint8_t> request(Request kind, const Writer& w) {
    pending_.emplace_back(next_tag_++, kind);
    return w.frame();
  }

  constexpr std::vector<std::uint8_t> fail(std::string_view why) {
    phase_ = Phase::failed;
    error_ = why;
    return {};
  }

  // The defaults are asked for by name, so a changed default needs no server-info round trip.
  constexpr std::vector<std::uint8_t> query_defaults() {
    auto out = request(Request::sink, Writer{command::get_sink_info, next_tag_}.u32(no_index).string("@DEFAULT_SINK@"));
    append(out, request(Request::source,
                        Writer{command::get_source_info, next_tag_}.u32(no_index).string("@DEFAULT_SOURCE@")));
    return out;
  }

  constexpr void set(std::optional<Device>& slot, std::optional<Device> d) {
    if (slot != d) {
      slot = std::move(d);
      changed_ = true;
    }
    const bool querying = std::ranges::any_of(pending_, [](const auto& p) {
      return p.second == Request::sink || p.second == Request::source;
    });
    if (changed_ && !querying) {
      ++revision_;
      changed_ = false;
    }
  }

  constexpr std::vector<std::uint8_t> packet(Bytes body) {
    Reader r{body};
    const auto cmd = r.u32();
    const auto tag = r.u32();
    if (!cmd || !tag) return fail("malformed packet");

    if (*cmd == command::subscribe_event) {
      const auto event = r.u32();
      if (!event) return fail("malformed subscription event");
      const auto facility = *event & facility_mask;
      if (phase_ == Phase::ready &&
          (facility == facility_sink || facility == facility_source || facility == facility_server))
        return query_defaults();
      return {};
    }

    const auto it = std::ranges::find(pending_, *tag, &std::pair<std::uint32_t, Request>::first);
    if (it == pending_.end()) return {};  // a reply nobody waits for
    const Request kind = it->second;
    pending_.erase(it);

    if (*cmd == command::error) {
      // No default device is an answer, not a failure: the module just hides.
      if (kind == Request::sink) set(sink_, std::nullopt);
      else if (kind == Request::source) set(source_, std::nullopt);
      else if (kind != Request::ack) return fail("server refused the handshake");
      return {};
    }
    if (*cmd != command::reply) return fail("unexpected command");

    switch (kind) {
      case Request::auth: {
        const auto version = r.u32();
        if (!version || (*version & 0xFFFF) < 16) return fail("server protocol too old");
        version_ = std::min(protocol_version, *version & 0xFFFF);
        phase_ = Phase::naming;
        constexpr std::pair<std::string_view, std::string_view> props[] = {{"application.name", "niri-bar"}};
        return request(Request::name, Writer{command::set_client_name, next_tag_}.proplist(props));
      }
      case Request::name: {
        phase_ = Phase::ready;
        auto out = request(Request::subscribe,
                           Writer{command::subscribe, next_tag_}.u32(mask_sink | mask_source | mask_server));
        append(out, query_defaults());
        return out;
      }
      case Request::sink:
      case Request::source: {
        auto d = read_device(r, version_);
        if (!d) return fail("malformed device info");
        set(kind == Request::sink ? sink_ : source_, std::move(d));
        return {};
      }
      case Request::subscribe:
      case Request::ack:
        return {};
    }
    return {};
  }

  Phase phase_ = Phase::authorizing;
  std::uint32_t version_ = protocol_version;
  std::string error_;
  std::uint32_t next_tag_ = 0;
  std::vector<std::pair<std::uint32_t, Request>> pending_;
  std::vector<std::uint8_t> in_;
  std::optional<Device> sink_, source_;
  std::uint64_t revision_ = 0;
  bool changed_ = false;  // a device changed since the last revision
};

}  // namespace nbar::pulse
