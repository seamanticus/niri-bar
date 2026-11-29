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
}  // namespace msg

}  // namespace nbar::wl
