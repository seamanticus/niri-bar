#pragma once

#include <sys/stat.h>

#include <ctime>
#include <optional>
#include <string>
#include <vector>

#include "modules/bar.hpp"
#include "modules/system.hpp"
#include "sys/power.hpp"
#include "sys/system.hpp"

// The I/O half of cpu, memory and temperature: one small read per module per interval.
namespace nbar::sys {

[[nodiscard]] inline bool exists(const std::string& path) {
  struct stat st{};
  return ::stat(path.c_str(), &st) == 0;
}

inline bool refresh(modules::Cpu& m, std::time_t now) {
  m.next_read = now + m.cfg.interval.value_or(10);
  const auto stat = read_text("/proc/stat");
  if (!stat) return false;
  auto times = parse_stat(*stat, read_text("/sys/devices/system/cpu/present").value_or(""));
  modules::CpuReading r;
  // The first reading has nothing to compare with; it shows once the second arrives.
  if (!m.last.empty()) r.usage = cpu_usage(m.last, times);
  m.last = std::move(times);
  if (m.sources.load)
    if (const auto load = read_text("/proc/loadavg").and_then([](const std::string& s) { return parse_loadavg(s); })) r.load = *load;
  if (m.sources.freq) r.freq = frequencies(parse_mhz(read_text("/proc/cpuinfo").value_or("")));
  const bool changed = r.usage != m.reading.usage || r.load != m.reading.load || r.freq.avg != m.reading.freq.avg ||
                       r.freq.min != m.reading.freq.min || r.freq.max != m.reading.freq.max;
  m.reading = std::move(r);
  return changed;
}

inline bool refresh(modules::Memory& m, std::time_t now) {
  m.next_read = now + m.cfg.interval.value_or(30);
  const auto text = read_text("/proc/meminfo");
  if (!text) return false;
  const auto info = parse_meminfo(*text);
  const bool changed = info != m.info;
  m.info = info;
  return changed;
}

// Finds the file once, as Waybar does at startup.
inline void locate(modules::Thermometer& m) {
  const auto list = [](const std::string& dir) { return entries(dir.c_str()); };
  const auto read = [](const std::string& p) { return read_text(p); };
  m.path = temperature_path(modules::temperature_source(m.cfg), list, read, [](const std::string& p) { return exists(p); });
}

inline bool refresh(modules::Thermometer& m, std::time_t now) {
  m.next_read = now + m.cfg.interval.value_or(10);
  auto t = m.path ? read_text(*m.path).and_then([](const std::string& s) { return parse_temperature(s); }) : std::nullopt;
  const bool changed = t != m.reading;
  m.reading = t;
  return changed;
}

}  // namespace nbar::sys
