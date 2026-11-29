#pragma once

#include <cstdint>
#include <string_view>

// The Wayland messages niri-bar sends and handles, written by hand. Opcodes, signatures and
// versions are checked against protocols/*.xml by tests/wl_test.cpp, which reflects over
// every constant in namespace msg, so an entry cannot be added without being checked.
namespace nbar::wl {

enum class Dir : std::uint8_t { request, event };

// zwlr_layer_shell_v1.layer; the values are the protocol's.
enum class Layer : std::uint32_t { background = 0, bottom = 1, top = 2, overlay = 3 };

struct Message {
  std::string_view interface;
  std::string_view name;
  Dir dir;
  std::uint16_t opcode;
  std::string_view signature;  // libwayland letters: i u s o n h, '?' marks nullable
  std::uint32_t since;
};

namespace msg {
using enum Dir;
inline constexpr Message display_sync{"wl_display", "sync", request, 0, "n", 1};
inline constexpr Message display_get_registry{"wl_display", "get_registry", request, 1, "n", 1};
inline constexpr Message display_error{"wl_display", "error", event, 0, "ous", 1};
inline constexpr Message display_delete_id{"wl_display", "delete_id", event, 1, "u", 1};

inline constexpr Message registry_bind{"wl_registry", "bind", request, 0, "usun", 1};
inline constexpr Message registry_global{"wl_registry", "global", event, 0, "usu", 1};
inline constexpr Message registry_global_remove{"wl_registry", "global_remove", event, 1, "u", 1};

inline constexpr Message callback_done{"wl_callback", "done", event, 0, "u", 1};

inline constexpr Message compositor_create_surface{"wl_compositor", "create_surface", request, 0, "n", 1};

inline constexpr Message surface_destroy{"wl_surface", "destroy", request, 0, "", 1};
inline constexpr Message surface_attach{"wl_surface", "attach", request, 1, "?oii", 1};
inline constexpr Message surface_commit{"wl_surface", "commit", request, 6, "", 1};
inline constexpr Message surface_set_buffer_scale{"wl_surface", "set_buffer_scale", request, 8, "i", 3};
inline constexpr Message surface_damage_buffer{"wl_surface", "damage_buffer", request, 9, "iiii", 4};
inline constexpr Message surface_preferred_buffer_scale{"wl_surface", "preferred_buffer_scale", event, 2, "i", 6};

inline constexpr Message shm_create_pool{"wl_shm", "create_pool", request, 0, "nhi", 1};
inline constexpr Message shm_pool_create_buffer{"wl_shm_pool", "create_buffer", request, 0, "niiiiu", 1};
inline constexpr Message shm_pool_destroy{"wl_shm_pool", "destroy", request, 1, "", 1};
inline constexpr Message buffer_destroy{"wl_buffer", "destroy", request, 0, "", 1};
inline constexpr Message buffer_release{"wl_buffer", "release", event, 0, "", 1};

inline constexpr Message output_release{"wl_output", "release", request, 0, "", 3};
inline constexpr Message output_name{"wl_output", "name", event, 4, "s", 4};

inline constexpr Message layer_shell_get_layer_surface{"zwlr_layer_shell_v1", "get_layer_surface", request, 0,
                                                       "no?ous", 1};
inline constexpr Message layer_surface_set_size{"zwlr_layer_surface_v1", "set_size", request, 0, "uu", 1};
inline constexpr Message layer_surface_set_anchor{"zwlr_layer_surface_v1", "set_anchor", request, 1, "u", 1};
inline constexpr Message layer_surface_set_exclusive_zone{"zwlr_layer_surface_v1", "set_exclusive_zone", request, 2,
                                                          "i", 1};
inline constexpr Message layer_surface_ack_configure{"zwlr_layer_surface_v1", "ack_configure", request, 6, "u", 1};
inline constexpr Message layer_surface_destroy{"zwlr_layer_surface_v1", "destroy", request, 7, "", 1};
inline constexpr Message layer_surface_configure{"zwlr_layer_surface_v1", "configure", event, 0, "uuu", 1};
inline constexpr Message layer_surface_closed{"zwlr_layer_surface_v1", "closed", event, 1, "", 1};

inline constexpr Message viewporter_get_viewport{"wp_viewporter", "get_viewport", request, 1, "no", 1};
inline constexpr Message viewport_destroy{"wp_viewport", "destroy", request, 0, "", 1};
inline constexpr Message viewport_set_destination{"wp_viewport", "set_destination", request, 2, "ii", 1};

inline constexpr Message fractional_get_fractional_scale{"wp_fractional_scale_manager_v1", "get_fractional_scale",
                                                         request, 1, "no", 1};
inline constexpr Message fractional_scale_destroy{"wp_fractional_scale_v1", "destroy", request, 0, "", 1};
inline constexpr Message fractional_scale_preferred_scale{"wp_fractional_scale_v1", "preferred_scale", event, 0, "u",
                                                          1};

inline constexpr Message seat_get_pointer{"wl_seat", "get_pointer", request, 0, "n", 1};
inline constexpr Message seat_release{"wl_seat", "release", request, 3, "", 5};
inline constexpr Message seat_capabilities{"wl_seat", "capabilities", event, 0, "u", 1};

inline constexpr Message pointer_release{"wl_pointer", "release", request, 1, "", 3};
inline constexpr Message pointer_enter{"wl_pointer", "enter", event, 0, "uoff", 1};
inline constexpr Message pointer_leave{"wl_pointer", "leave", event, 1, "uo", 1};
inline constexpr Message pointer_motion{"wl_pointer", "motion", event, 2, "uff", 1};
inline constexpr Message pointer_button{"wl_pointer", "button", event, 3, "uuuu", 1};
inline constexpr Message pointer_axis{"wl_pointer", "axis", event, 4, "uuf", 1};
inline constexpr Message pointer_frame{"wl_pointer", "frame", event, 5, "", 5};
inline constexpr Message pointer_axis_discrete{"wl_pointer", "axis_discrete", event, 8, "ui", 5};

inline constexpr Message cursor_shape_get_pointer{"wp_cursor_shape_manager_v1", "get_pointer", request, 1, "no", 1};
inline constexpr Message cursor_shape_set_shape{"wp_cursor_shape_device_v1", "set_shape", request, 1, "uu", 1};
inline constexpr Message cursor_shape_device_destroy{"wp_cursor_shape_device_v1", "destroy", request, 0, "", 1};

inline constexpr Message wm_base_create_positioner{"xdg_wm_base", "create_positioner", request, 1, "n", 1};
inline constexpr Message wm_base_get_xdg_surface{"xdg_wm_base", "get_xdg_surface", request, 2, "no", 1};
inline constexpr Message wm_base_pong{"xdg_wm_base", "pong", request, 3, "u", 1};
inline constexpr Message wm_base_ping{"xdg_wm_base", "ping", event, 0, "u", 1};

inline constexpr Message positioner_destroy{"xdg_positioner", "destroy", request, 0, "", 1};
inline constexpr Message positioner_set_size{"xdg_positioner", "set_size", request, 1, "ii", 1};
inline constexpr Message positioner_set_anchor_rect{"xdg_positioner", "set_anchor_rect", request, 2, "iiii", 1};
inline constexpr Message positioner_set_anchor{"xdg_positioner", "set_anchor", request, 3, "u", 1};
inline constexpr Message positioner_set_gravity{"xdg_positioner", "set_gravity", request, 4, "u", 1};
inline constexpr Message positioner_set_constraint_adjustment{"xdg_positioner", "set_constraint_adjustment", request,
                                                              5, "u", 1};
inline constexpr Message positioner_set_offset{"xdg_positioner", "set_offset", request, 6, "ii", 1};

inline constexpr Message xdg_surface_destroy{"xdg_surface", "destroy", request, 0, "", 1};
inline constexpr Message xdg_surface_get_popup{"xdg_surface", "get_popup", request, 2, "n?oo", 1};
inline constexpr Message xdg_surface_ack_configure{"xdg_surface", "ack_configure", request, 4, "u", 1};
inline constexpr Message xdg_surface_configure{"xdg_surface", "configure", event, 0, "u", 1};

inline constexpr Message popup_destroy{"xdg_popup", "destroy", request, 0, "", 1};
inline constexpr Message popup_configure{"xdg_popup", "configure", event, 0, "iiii", 1};
inline constexpr Message popup_done{"xdg_popup", "popup_done", event, 1, "", 1};

inline constexpr Message layer_surface_get_popup{"zwlr_layer_surface_v1", "get_popup", request, 5, "o", 1};
}  // namespace msg

}  // namespace nbar::wl
