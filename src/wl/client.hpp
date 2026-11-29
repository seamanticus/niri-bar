#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "wl/protocol.hpp"
#include "wl/wire.hpp"

// One layer-shell bar per output. No I/O here: socket bytes go in, requests come out, and
// the caller owns the shared memory the bars draw into (see targets() and present()).
namespace nbar::wl {

struct Options {
  std::int32_t height = 24;  // logical pixels
  bool exclusive = true;     // reserve the bar's height so windows do not cover it
  bool bottom = false;       // anchor to the bottom edge instead of the top
  Layer layer = Layer::top;
};

enum class Phase : std::uint8_t { binding, running, failed };

// Pointer input, in the order it happened. Buttons are reported on press, as Waybar acts;
// scrolls are one per wheel notch, or per 10 units of smooth (touchpad) scrolling.
enum class Input : std::uint8_t { left, middle, right, back, forward, scroll_up, scroll_down, scroll_left, scroll_right };

struct PointerEvent {
  std::uint32_t output;  // the bar's output name
  std::int32_t x;        // logical pixels from the bar's left edge
  Input input;
  friend constexpr bool operator==(PointerEvent, PointerEvent) = default;
};

// Where the pointer is, for :hover; nullopt when it is over no bar.
struct Hover {
  std::uint32_t output;
  std::int32_t x;
  friend constexpr bool operator==(Hover, Hover) = default;
};

// A bar ready for its next frame. Pixels are premultiplied ARGB8888 (host order), row 0 at
// the top, starting at byte offset in the caller's pool. When new_pool is set the caller
// must provide a fresh pool of pool_size bytes; the previous one may be dropped.
struct Target {
  std::uint32_t output;  // the output's registry name, stable while it is connected
  std::int32_t width, height, stride;
  std::size_t offset, pool_size;
  std::size_t slot;
  bool new_pool;
  std::uint32_t scale120;  // buffer pixels per logical pixel, times 120
};

class Client {
 public:
  constexpr explicit Client(Options o) : opt_{o} {}

  // Queues get_registry and a sync whose reply marks the end of the initial globals.
  constexpr void start() {
    registry_ = add(Kind::registry);
    Request{display_id, msg::display_get_registry}.new_id(registry_).into(out_);
    sync_ = add(Kind::callback);
    Request{display_id, msg::display_sync}.new_id(sync_).into(out_);
  }

  // Bytes read from the socket, in any split.
  constexpr void receive(Bytes data) {
    in_.insert(in_.end(), data.begin(), data.end());
    std::size_t at = 0;
    while (phase_ != Phase::failed) {
      const auto next = next_event(Bytes{in_}.subspan(at));
      if (!next) break;
      if (next->second == 0) return fail("malformed message from the compositor");
      dispatch(next->first);
      at += next->second;
    }
    in_.erase(in_.begin(), in_.begin() + static_cast<std::ptrdiff_t>(at));
  }

  // Requests queued since the last call.
  [[nodiscard]] constexpr Outbox take() { return std::exchange(out_, {}); }

  // Pointer input since the last call.
  [[nodiscard]] constexpr std::vector<PointerEvent> take_input() { return std::exchange(input_, {}); }
  [[nodiscard]] constexpr std::optional<Hover> hover() const {
    if (!pointer_bar_) return std::nullopt;
    return Hover{*pointer_bar_, logical_x()};
  }

  [[nodiscard]] constexpr Phase phase() const { return phase_; }
  [[nodiscard]] constexpr std::string_view error() const { return error_; }
  [[nodiscard]] constexpr bool alive(std::uint32_t output) const { return find_bar(output) != nullptr; }
  // The output's connector name ("eDP-1"), empty until the compositor has sent it.
  [[nodiscard]] constexpr std::string_view connector(std::uint32_t output) const {
    const Bar* b = find_bar(output);
    return b ? std::string_view{b->connector} : std::string_view{};
  }

  // Redraw every bar, e.g. because what they show changed.
  constexpr void invalidate() {
    for (auto& b : bars_) b.dirty = true;
  }

  // Bars that are configured, need a frame and have a buffer the compositor is not reading.
  [[nodiscard]] constexpr std::vector<Target> targets() const {
    std::vector<Target> out;
    for (const auto& b : bars_) {
      if (!b.surface || !b.configured || !b.dirty) continue;
      const auto w = pixels(b, b.width), h = pixels(b, b.height);
      const bool new_pool = !b.buffer[0] || w != b.pool_w || h != b.pool_h;
      std::size_t slot = 0;
      if (!new_pool) {
        while (slot < b.buffer.size() && b.busy[slot]) ++slot;
        if (slot == b.buffer.size()) continue;  // both on screen; release() brings one back
      }
      const auto frame = std::size_t(w) * 4 * std::size_t(h);
      out.push_back({b.output_name, w, h, w * 4, slot * frame, 2 * frame, slot, new_pool, b.scale120});
    }
    return out;
  }

  // Shows the frame the caller drew for t. pool_fd is read only when t.new_pool; it is
  // borrowed until the queued requests are sent.
  constexpr void present(const Target& t, int pool_fd) {
    Bar* b = find_bar(t.output);
    if (!b || !b->surface) return;
    if (t.new_pool) {
      drop_buffers(*b);
      const auto pool = next_id_++;
      Request{shm_, msg::shm_create_pool}.new_id(pool).fd(pool_fd).i32(static_cast<std::int32_t>(t.pool_size)).into(out_);
      for (std::size_t s = 0; s < b->buffer.size(); ++s) {
        b->buffer[s] = add(Kind::buffer, b->output_name, s);
        Request{pool, msg::shm_pool_create_buffer}
            .new_id(b->buffer[s])
            .i32(static_cast<std::int32_t>(s * std::size_t(t.stride) * std::size_t(t.height)))
            .i32(t.width)
            .i32(t.height)
            .i32(t.stride)
            .u32(argb8888)
            .into(out_);
      }
      Request{pool, msg::shm_pool_destroy}.into(out_);  // the buffers keep the memory alive
      b->pool_w = t.width, b->pool_h = t.height;
    }
    Request{b->surface, msg::surface_attach}.object(b->buffer[t.slot]).i32(0).i32(0).into(out_);
    Request{b->surface, msg::surface_damage_buffer}.i32(0).i32(0).i32(t.width).i32(t.height).into(out_);
    if (b->viewport)
      Request{b->viewport, msg::viewport_set_destination}.i32(b->width).i32(b->height).into(out_);
    else
      Request{b->surface, msg::surface_set_buffer_scale}.i32(static_cast<std::int32_t>(b->scale120 / 120)).into(out_);
    Request{b->surface, msg::surface_commit}.into(out_);
    b->busy[t.slot] = true;
    b->dirty = false;
  }

 private:
  static constexpr std::uint32_t display_id = 1;
  static constexpr std::uint32_t argb8888 = 0;  // wl_shm format every compositor supports
  static constexpr std::uint32_t anchor_top = 1, anchor_bottom = 2, anchor_left = 4, anchor_right = 8;

  enum class Kind : std::uint8_t { registry, callback, global, output, surface, layer_surface, fractional, buffer, seat,
                                   pointer };

  struct Object {
    std::uint32_t id;
    Kind kind;
    std::uint32_t output;  // owning bar's output name, where there is one
    std::size_t slot;      // buffers only
  };

  struct Bar {
    std::uint32_t output_name, output_id, output_version;
    std::string connector;  // wl_output.name (v4), e.g. "eDP-1": what niri calls the output
    std::uint32_t surface = 0, layer = 0, viewport = 0, fractional = 0;
    std::int32_t width = 0, height = 0;  // logical, from configure
    std::uint32_t scale120 = 120;
    bool configured = false, dirty = true;
    std::int32_t pool_w = 0, pool_h = 0;
    std::array<std::uint32_t, 2> buffer{};
    std::array<bool, 2> busy{};
  };

  // Ids are never reused: a bar allocates a handful per resize, far below the 2^24 range.
  constexpr std::uint32_t add(Kind k, std::uint32_t output = 0, std::size_t slot = 0) {
    const auto id = next_id_++;
    objects_.push_back({id, k, output, slot});
    return id;
  }
  constexpr void forget(std::uint32_t id) {
    std::erase_if(objects_, [id](const Object& o) { return o.id == id; });
  }
  [[nodiscard]] constexpr const Object* object(std::uint32_t id) const {
    const auto it = std::ranges::find(objects_, id, &Object::id);
    return it == objects_.end() ? nullptr : &*it;
  }
  [[nodiscard]] constexpr Bar* find_bar(std::uint32_t output) {
    const auto it = std::ranges::find(bars_, output, &Bar::output_name);
    return it == bars_.end() ? nullptr : &*it;
  }
  [[nodiscard]] constexpr const Bar* find_bar(std::uint32_t output) const {
    const auto it = std::ranges::find(bars_, output, &Bar::output_name);
    return it == bars_.end() ? nullptr : &*it;
  }

  // Fractional scales go through a viewport, rounded half up as the protocol rounds sizes.
  [[nodiscard]] static constexpr std::int32_t pixels(const Bar& b, std::int32_t logical) {
    if (b.viewport) return static_cast<std::int32_t>((std::int64_t{logical} * b.scale120 + 60) / 120);
    return logical * static_cast<std::int32_t>(b.scale120 / 120);
  }

  constexpr void fail(std::string_view why) {
    phase_ = Phase::failed;
    error_ = why;
  }

  constexpr std::uint32_t bind(std::uint32_t name, std::string_view iface, std::uint32_t version, Kind k) {
    const auto id = add(k, name);
    Request{registry_, msg::registry_bind}.u32(name).string(iface).u32(version).new_id(id).into(out_);
    return id;
  }

  constexpr void create_surface(Bar& b) {
    b.surface = add(Kind::surface, b.output_name);
    Request{compositor_, msg::compositor_create_surface}.new_id(b.surface).into(out_);
    if (fractional_ && viewporter_) {
      b.fractional = add(Kind::fractional, b.output_name);
      Request{fractional_, msg::fractional_get_fractional_scale}.new_id(b.fractional).object(b.surface).into(out_);
      b.viewport = next_id_++;  // receives no events
      Request{viewporter_, msg::viewporter_get_viewport}.new_id(b.viewport).object(b.surface).into(out_);
    }
    b.layer = add(Kind::layer_surface, b.output_name);
    Request{layer_shell_, msg::layer_shell_get_layer_surface}
        .new_id(b.layer)
        .object(b.surface)
        .object(b.output_id)
        .u32(static_cast<std::uint32_t>(opt_.layer))
        .string("niri-bar")
        .into(out_);
    Request{b.layer, msg::layer_surface_set_size}.u32(0).u32(static_cast<std::uint32_t>(opt_.height)).into(out_);
    Request{b.layer, msg::layer_surface_set_anchor}
        .u32((opt_.bottom ? anchor_bottom : anchor_top) | anchor_left | anchor_right)
        .into(out_);
    Request{b.layer, msg::layer_surface_set_exclusive_zone}.i32(opt_.exclusive ? opt_.height : 0).into(out_);
    Request{b.surface, msg::surface_commit}.into(out_);  // no buffer: asks for the first configure
  }

  constexpr void drop_buffers(Bar& b) {
    for (auto& id : b.buffer) {
      if (id) Request{id, msg::buffer_destroy}.into(out_), forget(id);
      id = 0;
    }
    b.busy = {};
  }

  constexpr void destroy_surface(Bar& b) {
    drop_buffers(b);
    if (b.viewport) Request{b.viewport, msg::viewport_destroy}.into(out_);
    if (b.fractional) Request{b.fractional, msg::fractional_scale_destroy}.into(out_), forget(b.fractional);
    if (b.layer) Request{b.layer, msg::layer_surface_destroy}.into(out_), forget(b.layer);
    if (b.surface) Request{b.surface, msg::surface_destroy}.into(out_), forget(b.surface);
    b.surface = b.layer = b.viewport = b.fractional = 0;
    b.configured = false;
  }

  constexpr void remove_output(std::uint32_t name) {
    Bar* b = find_bar(name);
    if (!b) return;
    destroy_surface(*b);
    if (b->output_version >= msg::output_release.since) Request{b->output_id, msg::output_release}.into(out_);
    forget(b->output_id);
    std::erase_if(bars_, [name](const Bar& x) { return x.output_name == name; });
  }

  constexpr void global(Args& a) {
    const auto name = a.u32();
    const auto iface = a.string();
    const auto version = a.u32();
    if (!name || !iface || !version || !a.done()) return fail("malformed wl_registry.global");
    const std::string_view i = *iface;
    if (i == "wl_compositor" && *version >= msg::surface_damage_buffer.since && !compositor_) {
      compositor_version_ = std::min(*version, msg::surface_preferred_buffer_scale.since);
      compositor_ = bind(*name, i, compositor_version_, Kind::global);
    } else if (i == "wl_shm" && !shm_) {
      shm_ = bind(*name, i, 1, Kind::global);
    } else if (i == "zwlr_layer_shell_v1" && !layer_shell_) {
      layer_shell_ = bind(*name, i, 1, Kind::global);
    } else if (i == "wp_viewporter" && !viewporter_) {
      viewporter_ = bind(*name, i, 1, Kind::global);
    } else if (i == "wp_fractional_scale_manager_v1" && !fractional_) {
      fractional_ = bind(*name, i, 1, Kind::global);
    } else if (i == "wp_cursor_shape_manager_v1" && !cursor_shape_) {
      cursor_shape_ = bind(*name, i, 1, Kind::global);
    } else if (i == "wl_seat" && !seat_) {
      // The first seat only: niri has one. v5 for pointer frames and release requests.
      if (*version < msg::pointer_frame.since) return;
      seat_name_ = *name;
      seat_ = bind(*name, i, msg::pointer_frame.since, Kind::seat);
    } else if (i == "wl_output") {
      const auto v = std::min(*version, msg::output_name.since);
      Bar bar{};
      bar.output_name = *name, bar.output_id = bind(*name, i, v, Kind::output), bar.output_version = v;
      bars_.push_back(std::move(bar));
      if (phase_ == Phase::running) create_surface(bars_.back());
    }
  }

  constexpr void initial_globals_done() {
    if (!compositor_) return fail("the compositor offers no wl_compositor v4 or newer");
    if (!shm_) return fail("the compositor offers no wl_shm");
    if (!layer_shell_) return fail("the compositor offers no zwlr_layer_shell_v1");
    phase_ = Phase::running;
    for (auto& b : bars_) create_surface(b);
  }

  constexpr void dispatch(const Event& e) {
    if (e.object == display_id) {
      if (e.opcode == msg::display_error.opcode) {
        Args a{msg::display_error, e.args};
        (void)a.object(), (void)a.u32();
        return fail("compositor error: " + a.string().value_or("(unreadable)"));
      }
      return;  // delete_id: ids are never reused, nothing to do
    }
    const Object* o = object(e.object);
    if (!o) return;  // an object we already destroyed, or one whose events we ignore
    const Object obj = *o;
    Bar* b = find_bar(obj.output);
    switch (obj.kind) {
      case Kind::registry:
        if (e.opcode == msg::registry_global.opcode) {
          Args a{msg::registry_global, e.args};
          return global(a);
        }
        if (e.opcode == msg::registry_global_remove.opcode) {
          Args a{msg::registry_global_remove, e.args};
          const auto name = a.u32();
          if (name && *name == seat_name_ && seat_) {
            drop_pointer();
            Request{seat_, msg::seat_release}.into(out_);
            forget(seat_);
            seat_ = seat_name_ = 0;
          } else if (name) {
            remove_output(*name);
          }
        }
        return;
      case Kind::callback:
        forget(obj.id);
        if (obj.id == sync_) initial_globals_done();
        return;
      case Kind::layer_surface:
        if (!b) return;
        if (e.opcode == msg::layer_surface_configure.opcode) {
          Args a{msg::layer_surface_configure, e.args};
          const auto serial = a.u32();
          const auto w = a.u32();
          const auto h = a.u32();
          if (!serial || !w || !h || !a.done()) return fail("malformed zwlr_layer_surface_v1.configure");
          Request{b->layer, msg::layer_surface_ack_configure}.u32(*serial).into(out_);
          if (*w == 0 || *h == 0 || *w > 1 << 15 || *h > 1 << 15) return;  // anchored left and right: 0 is not expected
          b->width = static_cast<std::int32_t>(*w), b->height = static_cast<std::int32_t>(*h);
          b->configured = b->dirty = true;
        } else if (e.opcode == msg::layer_surface_closed.opcode) {
          destroy_surface(*b);  // the compositor took it away; the output keeps no bar
        }
        return;
      case Kind::fractional:
        if (b && e.opcode == msg::fractional_scale_preferred_scale.opcode) {
          Args a{msg::fractional_scale_preferred_scale, e.args};
          const auto s = a.u32();
          if (s && *s >= 120 / 4 && *s <= 120 * 16 && *s != b->scale120) b->scale120 = *s, b->dirty = true;
        }
        return;
      case Kind::surface:
        if (b && !b->fractional && e.opcode == msg::surface_preferred_buffer_scale.opcode) {
          Args a{msg::surface_preferred_buffer_scale, e.args};
          const auto s = a.i32();
          if (s && *s >= 1 && *s <= 16 && std::uint32_t(*s) * 120 != b->scale120)
            b->scale120 = std::uint32_t(*s) * 120, b->dirty = true;
        }
        return;
      case Kind::buffer:
        if (b && e.opcode == msg::buffer_release.opcode) b->busy[obj.slot] = false;
        return;
      case Kind::seat:
        if (e.opcode == msg::seat_capabilities.opcode) {
          Args a{msg::seat_capabilities, e.args};
          const auto caps = a.u32();
          if (!caps) return fail("malformed wl_seat.capabilities");
          const bool has_pointer = (*caps & 1) != 0;
          if (has_pointer && !pointer_) {
            pointer_ = add(Kind::pointer);
            Request{seat_, msg::seat_get_pointer}.new_id(pointer_).into(out_);
            if (cursor_shape_) {
              cursor_device_ = next_id_++;  // receives no events
              Request{cursor_shape_, msg::cursor_shape_get_pointer}.new_id(cursor_device_).object(pointer_).into(out_);
            }
          } else if (!has_pointer && pointer_) {
            drop_pointer();
          }
        }
        return;
      case Kind::pointer:
        return pointer_event(e);
      case Kind::output:
        if (b && e.opcode == msg::output_name.opcode) {
          Args a{msg::output_name, e.args};
          if (auto n = a.string(); n && *n != b->connector) b->connector = std::move(*n), b->dirty = true;
        }
        return;  // geometry and modes: not needed
      case Kind::global:
        return;  // wl_shm formats
    }
  }

  constexpr void drop_pointer() {
    if (cursor_device_) Request{cursor_device_, msg::cursor_shape_device_destroy}.into(out_);
    if (pointer_) Request{pointer_, msg::pointer_release}.into(out_), forget(pointer_);
    pointer_ = cursor_device_ = 0;
    pointer_bar_.reset();
    frame_ = {};
  }

  // The bar whose surface this is, if any.
  [[nodiscard]] constexpr std::optional<std::uint32_t> bar_of_surface(std::uint32_t surface) const {
    for (const auto& b : bars_)
      if (b.surface == surface && surface != 0) return b.output_name;
    return std::nullopt;
  }

  // Linux input codes (BTN_LEFT ...) in Waybar's button order 1, 2, 3, 8, 9.
  static constexpr std::optional<Input> button_of(std::uint32_t code) {
    switch (code) {
      case 0x110: return Input::left;
      case 0x112: return Input::middle;
      case 0x111: return Input::right;
      case 0x113: return Input::back;
      case 0x114: return Input::forward;
      default: return std::nullopt;
    }
  }

  // Scroll arrives as axis (smooth, wl_fixed) and, for wheels, axis_discrete (notches)
  // events, ended by a frame. Notches win over the smooth value of the same frame.
  struct Frame {
    std::int32_t discrete[2]{};  // vertical, horizontal
    std::int32_t smooth[2]{};    // wl_fixed
  };

  constexpr void scroll_steps(std::int32_t steps, std::size_t axis) {
    if (!pointer_bar_) return;
    const Input neg = axis == 0 ? Input::scroll_up : Input::scroll_left;
    const Input pos = axis == 0 ? Input::scroll_down : Input::scroll_right;
    for (std::int32_t i = 0; i < (steps < 0 ? -steps : steps) && i < 16; ++i)
      input_.push_back({*pointer_bar_, logical_x(), steps < 0 ? neg : pos});
  }

  constexpr void end_frame() {
    for (std::size_t axis = 0; axis < 2; ++axis) {
      if (frame_.discrete[axis]) {
        scroll_steps(frame_.discrete[axis], axis);
        smooth_acc_[axis] = 0;
      } else if (frame_.smooth[axis]) {
        // 10 units is libinput's wheel notch; a touchpad scrolls one step per 10 units.
        constexpr std::int32_t notch = 10 * 256;
        smooth_acc_[axis] += frame_.smooth[axis];
        const std::int32_t steps = smooth_acc_[axis] / notch;
        smooth_acc_[axis] -= steps * notch;
        scroll_steps(steps, axis);
      }
    }
    frame_ = {};
  }

  constexpr void pointer_event(const Event& e) {
    if (e.opcode == msg::pointer_enter.opcode) {
      Args a{msg::pointer_enter, e.args};
      const auto serial = a.u32();
      const auto surface = a.object();
      const auto x = a.fixed();
      if (!serial || !surface || !x) return fail("malformed wl_pointer.enter");
      pointer_x_ = *x;
      pointer_bar_ = bar_of_surface(*surface);
      smooth_acc_[0] = smooth_acc_[1] = 0;
      if (pointer_bar_ && cursor_device_)
        Request{cursor_device_, msg::cursor_shape_set_shape}.u32(*serial).u32(cursor_default).into(out_);
    } else if (e.opcode == msg::pointer_leave.opcode) {
      pointer_bar_.reset();
    } else if (e.opcode == msg::pointer_motion.opcode) {
      Args a{msg::pointer_motion, e.args};
      (void)a.u32();
      if (const auto x = a.fixed()) pointer_x_ = *x;
    } else if (e.opcode == msg::pointer_button.opcode) {
      Args a{msg::pointer_button, e.args};
      (void)a.u32(), (void)a.u32();
      const auto code = a.u32();
      const auto state = a.u32();
      if (!code || !state) return fail("malformed wl_pointer.button");
      const auto input = button_of(*code);
      if (pointer_bar_ && input && *state == 1) input_.push_back({*pointer_bar_, logical_x(), *input});
    } else if (e.opcode == msg::pointer_axis.opcode) {
      Args a{msg::pointer_axis, e.args};
      (void)a.u32();
      const auto axis = a.u32();
      const auto value = a.fixed();
      if (axis && value && *axis < 2) frame_.smooth[*axis] += *value;
    } else if (e.opcode == msg::pointer_axis_discrete.opcode) {
      Args a{msg::pointer_axis_discrete, e.args};
      const auto axis = a.u32();
      const auto steps = a.i32();
      if (axis && steps && *axis < 2) frame_.discrete[*axis] += *steps;
    } else if (e.opcode == msg::pointer_frame.opcode) {
      end_frame();
    }
  }

  static constexpr std::uint32_t cursor_default = 1;  // wp_cursor_shape_device_v1.shape.default

  // Whole logical pixels, rounded down (a negative wl_fixed must not round towards zero).
  [[nodiscard]] constexpr std::int32_t logical_x() const {
    return pointer_x_ >= 0 ? pointer_x_ / 256 : -((-pointer_x_ + 255) / 256);
  }

  Options opt_;
  Phase phase_ = Phase::binding;
  std::string error_;
  std::uint32_t next_id_ = display_id + 1;
  std::uint32_t registry_ = 0, sync_ = 0, compositor_ = 0, compositor_version_ = 0, shm_ = 0, layer_shell_ = 0,
                viewporter_ = 0, fractional_ = 0, cursor_shape_ = 0, seat_ = 0, seat_name_ = 0, pointer_ = 0,
                cursor_device_ = 0;
  std::optional<std::uint32_t> pointer_bar_;  // output name of the bar under the pointer
  std::int32_t pointer_x_ = 0;                // wl_fixed, surface-local
  Frame frame_;
  std::int32_t smooth_acc_[2]{};
  std::vector<PointerEvent> input_;
  std::vector<Object> objects_;
  std::vector<Bar> bars_;
  std::vector<std::uint8_t> in_;
  Outbox out_;
};

}  // namespace nbar::wl
