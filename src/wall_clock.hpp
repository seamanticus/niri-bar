#pragma once

#include <time.h>

#include <ctime>

namespace nbar {

// Whole seconds of CLOCK_REALTIME. Not std::time: glibc reads the coarse clock, which lags a
// timerfd that just fired at a second boundary, so a deadline of "the next second" is already past.
[[nodiscard]] inline std::time_t wall_seconds() {
  timespec ts{};
  ::clock_gettime(CLOCK_REALTIME, &ts);
  return ts.tv_sec;
}

// Whole seconds since boot, counting suspend. Interval deadlines use it: unlike the wall clock
// it never jumps back (a step back would stall every interval), and after resume it is past
// every deadline that elapsed while asleep, so modules refresh at once.
[[nodiscard]] inline std::time_t boot_seconds() {
  timespec ts{};
  ::clock_gettime(CLOCK_BOOTTIME, &ts);
  return ts.tv_sec;
}

}  // namespace nbar
