#pragma once

#include <algorithm>
#include <cstdint>
#include <ctime>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "modules/modules.hpp"

// A custom module's script, without the process: the bar reports what happened to it (spawned,
// printed, closed its output, exited) and does what the returned Action says. Times are
// boot_seconds().
namespace nbar::modules {

enum class Action : std::uint8_t {
  none,
  spawn,    // start the script
  restart,  // stop the running one (its whole process group), then start it again
};

class Script {
 public:
  // interval unset: the script runs continuously and each line it prints is an update.
  constexpr Script(std::optional<std::int32_t> interval, ReturnType type) : interval_{interval}, type_{type} {}

  [[nodiscard]] constexpr bool continuous() const { return !interval_; }
  [[nodiscard]] constexpr bool running() const { return running_; }
  [[nodiscard]] constexpr const std::optional<Output>& output() const { return output_; }
  // The last run exited non-zero or could not start: Waybar hides the module.
  [[nodiscard]] constexpr bool failed() const { return failed_; }
  // When tick() next has work; continuous scripts never do.
  [[nodiscard]] constexpr std::optional<std::time_t> due() const {
    if (continuous()) return std::nullopt;
    return running_ ? started_ + 2 * std::time_t{*interval_} : next_run_;
  }

  // Startup.
  [[nodiscard]] constexpr Action begin(std::time_t now) {
    next_run_ = now;
    return continuous() ? Action::spawn : tick(now);
  }

  // Interval mode: the next run when it is due. A run still going two intervals after it
  // started is taken to hang (a network call without a timeout) and replaced, so the module
  // recovers instead of staying stale for good.
  [[nodiscard]] constexpr Action tick(std::time_t now) {
    if (continuous()) return Action::none;
    if (running_ && now >= started_ + 2 * std::time_t{*interval_}) {
      next_run_ = now + *interval_;
      return Action::restart;
    }
    if (running_ || now < next_run_) return Action::none;
    next_run_ = now + *interval_;
    return Action::spawn;
  }

  // A signal or click asked for fresh output: a continuous script restarts, an interval one runs
  // now unless a run is already going.
  [[nodiscard]] constexpr Action rerun() const {
    if (continuous()) return Action::restart;
    return running_ ? Action::none : Action::spawn;
  }

  // The bar did what an Action said; ok is whether the process started.
  constexpr void spawned(bool ok, std::time_t now) {
    running_ = ok, eof_ = false, status_.reset(), collected_.clear(), lines_ = LineBuffer{}, started_ = now;
    if (!ok) failed_ = true;
  }

  // Output read from the script. Returns whether what the module shows changed.
  [[nodiscard]] constexpr bool printed(std::string_view data) {
    if (!running_) return false;
    if (!continuous()) {
      if (collected_.size() < max_collected) collected_ += data.substr(0, max_collected - collected_.size());
      return false;
    }
    bool changed = false;
    for (const auto& line : lines_.feed(data))
      if (auto o = parse(line)) changed = set(std::move(o), false) || changed;
    return changed;
  }

  // The script closed its output; returns whether the module changed.
  [[nodiscard]] constexpr bool closed() {
    if (!running_) return false;
    eof_ = true;
    return finish();
  }

  // The process was reaped with this status; returns whether the module changed.
  [[nodiscard]] constexpr bool exited(int status) {
    if (!running_) return false;
    status_ = status;
    return finish();
  }

  // The bar stopped the process itself (before a restart): nothing more will be reported for it.
  constexpr void abandon() { running_ = false, eof_ = false, status_.reset(); }

  static constexpr std::size_t max_collected = 1024 * 1024;

 private:
  [[nodiscard]] constexpr std::optional<Output> parse(std::string_view text) const {
    return type_ == ReturnType::json ? parse_json_output(text) : std::optional{parse_plain_output(text)};
  }

  constexpr bool set(std::optional<Output> o, bool fail) {
    const bool changed = o != output_ || fail != failed_;
    output_ = std::move(o), failed_ = fail;
    return changed;
  }

  // Interval mode finishes once the output is closed and the process reaped, in either order.
  constexpr bool finish() {
    if (!eof_ || !status_) return false;
    running_ = false;
    const bool fail = *status_ != 0;
    if (continuous()) {
      // A continuous script that exits keeps its last line; only a failure hides it.
      const bool changed = fail != failed_;
      failed_ = fail;
      return changed;
    }
    return set(parse(collected_), fail);
  }

  std::optional<std::int32_t> interval_;
  ReturnType type_;
  bool running_ = false, eof_ = false, failed_ = false;
  std::optional<int> status_;
  std::time_t next_run_ = 0, started_ = 0;
  std::string collected_;  // interval mode: everything the run printed
  LineBuffer lines_;       // continuous mode
  std::optional<Output> output_;
};

}  // namespace nbar::modules
