#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

// Kernel uevents (NETLINK_KOBJECT_UEVENT): "action@devpath\0KEY=value\0...". The bar only
// needs to know which device of which subsystem changed, then rereads its sysfs files.
namespace nbar::sys {

struct Uevent {
  std::string action, subsystem, name;  // name: the device's sysfs name, the last DEVPATH part
  friend constexpr bool operator==(const Uevent&, const Uevent&) = default;
};

// nullopt for anything that is not a kernel uevent (libudev's own messages start with "libudev").
[[nodiscard]] constexpr std::optional<Uevent> parse_uevent(std::string_view msg) {
  const auto first = msg.substr(0, msg.find('\0'));
  const auto at = first.find('@');
  if (at == first.npos || first.starts_with("libudev")) return std::nullopt;
  Uevent e;
  std::string_view devpath = first.substr(at + 1);
  std::size_t i = first.size() + 1;
  while (i < msg.size()) {
    const auto end = msg.find('\0', i);
    const auto field = msg.substr(i, end == msg.npos ? msg.npos : end - i);
    if (field.starts_with("ACTION=")) e.action = field.substr(7);
    else if (field.starts_with("SUBSYSTEM=")) e.subsystem = field.substr(10);
    else if (field.starts_with("DEVPATH=")) devpath = field.substr(8);
    if (end == msg.npos) break;
    i = end + 1;
  }
  if (e.action.empty()) e.action = first.substr(0, at);
  const auto slash = devpath.rfind('/');
  e.name = devpath.substr(slash == devpath.npos ? 0 : slash + 1);
  if (e.subsystem.empty() || e.name.empty()) return std::nullopt;
  return e;
}

}  // namespace nbar::sys
