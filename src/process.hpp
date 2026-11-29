#pragma once

#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/types.h>
#include <unistd.h>

#include <optional>
#include <string>
#include <utility>

#include "fd.hpp"

extern char** environ;

namespace nbar {

// A script run as `sh -c COMMAND` in its own process group, stdout piped to us. Destroying
// the handle stops the whole group (a script's own children too); the bar's SIGCHLD loop
// reaps the processes.
class Child {
 public:
  [[nodiscard]] static std::optional<Child> spawn(const std::string& command) {
    int pipefd[2];
    if (::pipe2(pipefd, O_CLOEXEC) != 0) return std::nullopt;
    Fd read_end{pipefd[0]}, write_end{pipefd[1]};

    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attr;
    ::posix_spawn_file_actions_init(&actions);
    ::posix_spawnattr_init(&attr);
    ::posix_spawn_file_actions_adddup2(&actions, write_end.get(), STDOUT_FILENO);
    ::posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    // The bar blocks the signals it reads through signalfd; a script must start with none
    // blocked and default handlers, or it could not be stopped with them.
    sigset_t none, all;
    ::sigemptyset(&none);
    ::sigfillset(&all);
    ::posix_spawnattr_setsigmask(&attr, &none);
    ::posix_spawnattr_setsigdefault(&attr, &all);
    ::posix_spawnattr_setpgroup(&attr, 0);
    ::posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETPGROUP);

    const char* argv[] = {"sh", "-c", command.c_str(), nullptr};
    pid_t pid = 0;
    // posix_spawn's argv is char* const* for C compatibility; it does not write through it.
    const int err = ::posix_spawn(&pid, "/bin/sh", &actions, &attr, const_cast<char* const*>(argv), environ);
    ::posix_spawn_file_actions_destroy(&actions);
    ::posix_spawnattr_destroy(&attr);
    if (err != 0) return std::nullopt;
    ::fcntl(read_end.get(), F_SETFL, O_NONBLOCK);
    return Child{pid, std::move(read_end)};
  }

  Child(Child&& o) noexcept : pid_{std::exchange(o.pid_, 0)}, out_{std::move(o.out_)} {}
  Child& operator=(Child&& o) noexcept {
    if (this != &o) {
      stop();
      pid_ = std::exchange(o.pid_, 0);
      out_ = std::move(o.out_);
    }
    return *this;
  }
  ~Child() { stop(); }

  [[nodiscard]] pid_t pid() const { return pid_; }
  [[nodiscard]] int out() const { return out_.get(); }
  // Once the process has been reaped its group may be reused: forget it so stop() is a no-op.
  void reaped() { pid_ = 0; }
  void close_out() { out_ = Fd{}; }

 private:
  Child(pid_t pid, Fd out) : pid_{pid}, out_{std::move(out)} {}
  void stop() {
    if (pid_ > 0) ::kill(-pid_, SIGTERM);
    pid_ = 0;
  }

  pid_t pid_ = 0;
  Fd out_;
};

// A click's command: `sh -c COMMAND` in its own process group with stdin and stdout on
// /dev/null, not stopped with the bar, so a terminal opened from it outlives a restart. The
// bar's SIGCHLD loop reaps it.
inline bool launch(const std::string& command) {
  posix_spawn_file_actions_t actions;
  posix_spawnattr_t attr;
  ::posix_spawn_file_actions_init(&actions);
  ::posix_spawnattr_init(&attr);
  ::posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
  ::posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
  sigset_t none, all;
  ::sigemptyset(&none);
  ::sigfillset(&all);
  ::posix_spawnattr_setsigmask(&attr, &none);
  ::posix_spawnattr_setsigdefault(&attr, &all);
  ::posix_spawnattr_setpgroup(&attr, 0);
  ::posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETPGROUP);
  const char* argv[] = {"sh", "-c", command.c_str(), nullptr};
  pid_t pid = 0;
  const int err = ::posix_spawn(&pid, "/bin/sh", &actions, &attr, const_cast<char* const*>(argv), environ);
  ::posix_spawn_file_actions_destroy(&actions);
  ::posix_spawnattr_destroy(&attr);
  return err == 0;
}

}  // namespace nbar
