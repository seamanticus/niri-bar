#pragma once

#include <dirent.h>
#include <linux/netlink.h>
#include <sys/socket.h>

#include <ctime>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "fd.hpp"
#include "file.hpp"
#include "modules/bar.hpp"
#include "modules/power.hpp"
#include "process.hpp"

// The I/O half of battery and backlight: sysfs reads and the kernel's uevent socket.
namespace nbar::sys {

inline constexpr const char* power_supply_dir = "/sys/class/power_supply";
inline constexpr const char* backlight_dir = "/sys/class/backlight";

[[nodiscard]] inline std::optional<std::string> read_text(const std::string& path) {
  auto b = read_file(path.c_str());
  if (!b) return std::nullopt;
  return std::string{b->begin(), b->end()};
}

// Entry names of a sysfs class directory, without . and ..
[[nodiscard]] inline std::vector<std::string> entries(const char* dir) {
  struct Close {
    void operator()(DIR* d) const { ::closedir(d); }
  };
  std::vector<std::string> out;
  const std::unique_ptr<DIR, Close> d{::opendir(dir)};
  if (!d) return out;
  while (const dirent* e = ::readdir(d.get()))
    if (e->d_name[0] != '.') out.emplace_back(e->d_name);
  return out;
}

// The kernel's uevent broadcast; readable by any user. Invalid fd when unavailable.
[[nodiscard]] inline Fd uevent_socket() {
  Fd fd{::socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_KOBJECT_UEVENT)};
  if (!fd) return fd;
  sockaddr_nl addr{};
  addr.nl_family = AF_NETLINK;
  addr.nl_groups = 1;  // the kernel's group; 2 is udev's re-broadcast
  if (::bind(fd.get(), reinterpret_cast<const sockaddr*>(&addr), sizeof addr) != 0) return Fd{};
  return fd;
}

// Finds the battery and adapter the config asks for (again after a hotplug).
inline void locate(modules::Battery& b) {
  std::vector<modules::Supply> supplies;
  for (auto& name : entries(power_supply_dir)) {
    const auto type = read_text(std::string{power_supply_dir} + "/" + name + "/type");
    supplies.push_back({std::move(name), std::string{modules::trim_line(type.value_or(""))}});
  }
  const auto in_dir = [](const std::optional<std::string>& n) -> std::optional<std::string> {
    return n.transform([](const std::string& s) { return std::string{power_supply_dir} + "/" + s; });
  };
  b.dir = in_dir(modules::pick_supply(supplies, b.cfg.bat, {"Battery"}));
  b.adapter = in_dir(modules::pick_supply(supplies, b.cfg.adapter, {"Mains", "USB"}));
}

// Rereads the battery; runs the battery events a new state calls for. Returns whether what
// the module shows changed.
inline bool refresh(modules::Battery& b, std::time_t now) {
  b.next_read = now + b.cfg.interval.value_or(60);
  const auto before = std::pair{b.info, b.state};
  if (!b.dir) {
    b.info = {}, b.state.clear();
    return before != std::pair{b.info, b.state};
  }
  const auto read = [](const std::string& p) { return read_text(p); };
  const auto files = modules::read_battery(*b.dir, read);
  const auto adapter = b.adapter ? modules::read_adapter(*b.adapter, read) : modules::AdapterFiles{};
  b.info = modules::battery_info(files, adapter,
                                 {b.cfg.design_capacity, b.cfg.full_at, b.cfg.full_at_plugged, b.adapter.has_value()});
  b.state = modules::state_of(b.cfg.states, b.info.capacity, true);
  auto ev = modules::battery_events(b.cfg.events, modules::status_class(b.info.status), b.state, b.info.capacity,
                                    std::move(b.last_event));
  b.last_event = std::move(ev.last);
  for (const auto& cmd : ev.commands) (void)launch(cmd);
  return before != std::pair{b.info, b.state};
}

inline bool refresh(modules::Backlight& b, std::time_t now) {
  b.next_read = b.cfg.interval ? now + *b.cfg.interval : 0;
  std::vector<modules::BacklightDevice> devices;
  for (auto& name : entries(backlight_dir)) {
    const std::string dir = std::string{backlight_dir} + "/" + name + "/";
    const auto max = read_text(dir + "max_brightness").and_then([](const std::string& s) { return modules::to_int(s); });
    const auto now_b = read_text(dir + std::string{modules::brightness_file(name)}).and_then([](const std::string& s) {
      return modules::to_int(s);
    });
    if (max && now_b) devices.push_back({std::move(name), *now_b, *max});
  }
  std::ranges::sort(devices, {}, &modules::BacklightDevice::name);
  const auto i = modules::pick_backlight(devices, b.cfg.device);
  auto next = i ? std::optional{devices[*i]} : std::nullopt;
  const bool changed = next != b.device;
  b.device = std::move(next);
  return changed;
}

}  // namespace nbar::sys
