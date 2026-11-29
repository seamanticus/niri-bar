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

}  // namespace nbar
