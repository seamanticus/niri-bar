// niri-bar: a status bar for niri.
//   niri-bar [-c CONFIG] [-s STYLE]
// Defaults: $XDG_CONFIG_HOME/niri-bar/config (or config.jsonc) and style.css (~/.config/niri-bar/...).

#include <poll.h>
#include <signal.h>
#include <sys/signalfd.h>
#include <sys/timerfd.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <clocale>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "config/bar.hpp"
#include "draw.hpp"
#include "eprint.hpp"
#include "fd.hpp"
#include "wall_clock.hpp"
#include "file.hpp"
#include "layout.hpp"
#include "modules/bar.hpp"
#include "niri/ipc.hpp"
#include "niri/state.hpp"
#include "niri/xkb.hpp"
#include "sys/power.hpp"
#include "sys/system_io.hpp"
#include "sys/uevent.hpp"
#include "paint.hpp"
#include "process.hpp"
#include "pulse/io.hpp"
#include "style/css.hpp"
#include "text/library.hpp"
#include "wl/client.hpp"
#include "wl/io.hpp"

namespace {

using namespace nbar;

// (Re)connects a pulseaudio module and sends the handshake; retries after 10 s on failure.
void connect_pulse(modules::Pulseaudio& m, std::time_t now, bool report_failure) {
  std::string path;
  m.client = pulse::Client{};
  m.sock = pulse::connect_server(path);
  if (m.sock && pulse::send_all(m.sock.get(), m.client.start(pulse::cookie()))) return;
  if (report_failure)
    eprintln("{}: cannot connect to {}: retrying every 10 s", m.name.id, path.empty() ? "pulse (no XDG_RUNTIME_DIR)" : path);
  m.sock = Fd{};
  m.next_retry = now + 10;
}

std::string config_dir() {
  if (const char* x = std::getenv("XDG_CONFIG_HOME"); x && *x) return std::string{x} + "/niri-bar";
  if (const char* h = std::getenv("HOME")) return std::string{h} + "/.config/niri-bar";
  return ".";
}


void report(const std::string& path, const config::Diagnostic& d, std::string_view kind) {
  eprintln("{}:{}:{}: {}: {}", path, d.line, d.column, kind, d.message);
}

// Carries out what the script's state machine asked for.
void act(modules::Custom& m, modules::Action a, std::time_t now) {
  if (a == modules::Action::none || !m.cfg.exec) return;
  if (a == modules::Action::restart) m.child.reset(), m.script.abandon();  // stops the whole process group
  m.child = Child::spawn(*m.cfg.exec);
  m.script.spawned(m.child.has_value(), now);
}

// Reads what the script printed so far; returns whether the module changed.
bool drain(modules::Custom& m) {
  bool changed = false;
  std::array<char, 4096> buf{};
  while (m.child && m.child->out() >= 0) {
    const auto n = ::read(m.child->out(), buf.data(), buf.size());
    if (n < 0 && errno == EINTR) continue;
    if (n < 0) break;  // EAGAIN: wait for more
    if (n == 0) {
      m.child->close_out();
      changed = m.script.closed() || changed;
      break;
    }
    changed = m.script.printed({buf.data(), static_cast<std::size_t>(n)}) || changed;
  }
  if (!m.script.running()) m.child.reset();
  return changed;
}

}  // namespace

int main(int argc, char** argv) {
  // Only time names follow the locale (%a, %b in the clock); numbers stay C so output is stable.
  std::setlocale(LC_TIME, "");
  // config wins over config.jsonc (the name editors lint as JSONC) when both exist.
  std::string config_path = config_dir() + "/config", style_path = config_dir() + "/style.css";
  if (::access(config_path.c_str(), F_OK) != 0 && ::access((config_path + ".jsonc").c_str(), F_OK) == 0)
    config_path += ".jsonc";
  for (int i = 1; i < argc; ++i) {
    const std::string_view a = argv[i];
    if ((a == "-c" || a == "-s") && i + 1 < argc) (a == "-c" ? config_path : style_path) = argv[++i];
    else {
      eprintln("usage: {} [-c CONFIG] [-s STYLE]", argv[0]);
      return 2;
    }
  }

  const auto config_text = read_text(config_path);
  if (!config_text) {
    eprintln("cannot read {}: {}", config_path, std::strerror(errno));
    return 1;
  }
  std::vector<config::Diagnostic> warnings;
  auto cfg = config::load(*config_text, warnings);
  if (!cfg) {
    report(config_path, cfg.error(), "error");
    return 1;
  }
  auto bar = modules::build(*cfg, warnings);
  if (!bar) {
    report(config_path, bar.error(), "error");
    return 1;
  }
  for (const auto& w : warnings) report(config_path, w, "warning");

  warnings.clear();
  const auto style_text = read_text(style_path);
  if (!style_text) eprintln("cannot read {}: {}; drawing unstyled", style_path, std::strerror(errno));
  auto user_sheet = style::parse(style_text.value_or(""), warnings);
  if (!user_sheet) {
    report(style_path, user_sheet.error(), "error");
    return 1;
  }
  // GTK's tooltip look, under the user's rules: a dark box and light text, readable when the
  // style says nothing about tooltips.
  std::vector<config::Diagnostic> ignored;
  const auto defaults = style::parse(
      "tooltip { background-color: rgba(30, 30, 30, 0.9); color: #ffffff; border-radius: 4px; padding: 6px; }", ignored);
  const auto sheet = defaults ? std::optional{user_sheet->under(*defaults)} : std::optional{*user_sheet};
  for (const auto& w : warnings) report(style_path, w, "warning");

  text::Library fonts{text::scan(text::font_dirs())};

  // Signals arrive on a signalfd; SIGRTMIN+N refreshes custom modules with "signal": N.
  sigset_t signals;
  ::sigemptyset(&signals);
  for (const int s : {SIGCHLD, SIGINT, SIGTERM, SIGHUP}) ::sigaddset(&signals, s);
  for (int s = SIGRTMIN; s <= SIGRTMAX; ++s) ::sigaddset(&signals, s);
  ::sigprocmask(SIG_BLOCK, &signals, nullptr);
  ::signal(SIGPIPE, SIG_IGN);
  // Waybar toggles and reloads on these; a `pkill -USR1` carried over from it must not kill us.
  ::signal(SIGUSR1, SIG_IGN);
  ::signal(SIGUSR2, SIG_IGN);
  const Fd sigfd{::signalfd(-1, &signals, SFD_CLOEXEC | SFD_NONBLOCK)};
  const Fd timer{::timerfd_create(CLOCK_REALTIME, TFD_CLOEXEC | TFD_NONBLOCK)};
  // Armed only while the pointer rests on a module: the tooltip's delay.
  const Fd hover_timer{::timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK)};
  const Fd interval_timer{::timerfd_create(CLOCK_BOOTTIME, TFD_CLOEXEC | TFD_NONBLOCK)};
  if (!sigfd || !timer || !hover_timer || !interval_timer) {
    eprintln("cannot create the signal or timer fd: {}", std::strerror(errno));
    return 1;
  }

  // The xkb registry for niri/language, as libxkbregistry loads it (exotic layouts included).
  if (bar->uses_language()) {
    const char* root = std::getenv("XKB_CONFIG_ROOT");
    const std::string dir = std::string{root && *root ? root : "/usr/share/X11/xkb"} + "/rules/";
    for (const char* file : {"evdev.xml", "evdev.extras.xml"})
      if (const auto xml = read_text(dir + file)) {
        auto layouts = niri::parse_registry(*xml);
        bar->xkb.insert(bar->xkb.end(), layouts.begin(), layouts.end());
      }
    if (bar->xkb.empty()) eprintln("cannot read {}evdev.xml: niri/language shows layouts by full name", dir);
  }

  // niri's event stream. Without it the niri modules stay empty and the rest still works.
  Fd niri_events;
  modules::LineBuffer niri_lines{1024 * 1024};  // a WindowsChanged with many windows is one long line
  if (bar->uses_niri()) {
    niri_events = niri::connect();
    if (!niri_events || !niri::send_line(niri_events.get(), R"("EventStream")")) {
      eprintln("cannot reach niri at $NIRI_SOCKET: the niri modules stay empty");
      niri_events = Fd{};
    }
  }

  // The widget under the pointer, by output; it only changes what is drawn if a rule uses :hover.
  std::optional<std::pair<std::uint32_t, layout::Hovered>> hovered;
  const bool hover_styles = sheet->uses_hover();
  const auto styled_tree = [&](std::string_view connector, std::optional<std::uint32_t> output = std::nullopt) {
    auto root = modules::tree(*bar, connector);
    if (hovered && output == hovered->first) (void)layout::mark_hover(root, hovered->second);
    std::vector<style::Node> path;
    layout::cascade(*sheet, root, path);
    return root;
  };

  // The configured height, or the text's natural height when none is set.
  const std::int32_t height = bar->settings.height.value_or(std::max(1, [&] {
    auto root = styled_tree("");
    return draw::natural_height(root, fonts);
  }()));

  const Fd sock = wl::connect_display();
  if (!sock) {
    eprintln("cannot connect to the Wayland display: {}", std::strerror(errno));
    return 1;
  }
  wl::Client wl{wl::Options{height, bar->settings.exclusive, bar->settings.position == config::Position::bottom,
                            bar->settings.layer}};
  wl.start();

  // Intervals count on the boot clock (see boot_seconds); only the clock module reads the wall.
  std::time_t now = boot_seconds();
  // Battery and backlight reread on the kernel's uevents; the socket is opened only if used.
  Fd uevents;
  for (auto& m : bar->modules) {
    if (auto* b = std::get_if<modules::Battery>(&m)) {
      sys::locate(*b);
      if (!b->dir) eprintln("{}: no battery{}", b->name.id, b->cfg.bat ? " named " + *b->cfg.bat : std::string{});
      (void)sys::refresh(*b, now);
    }
    if (auto* b = std::get_if<modules::Backlight>(&m)) (void)sys::refresh(*b, now);
    if (auto* c = std::get_if<modules::Cpu>(&m)) {
      (void)sys::refresh(*c, now);
      c->next_read = now + 1;  // a second reading one second on gives the first usage
    }
    if (auto* x = std::get_if<modules::Memory>(&m)) (void)sys::refresh(*x, now);
    if (auto* p = std::get_if<modules::Pulseaudio>(&m)) connect_pulse(*p, now, true);
    if (auto* n = std::get_if<modules::Network>(&m)) {
      if (!n->live->open()) eprintln("{}: cannot open rtnetlink: {}", n->name.id, std::strerror(errno));
      else if (!n->live->genl) eprintln("{}: no nl80211: wifi details stay empty", n->name.id);
      n->live->sample();
      n->next_read = now + n->cfg.interval.value_or(60);
    }
    if (auto* t = std::get_if<modules::Thermometer>(&m)) {
      sys::locate(*t);
      if (!t->path) eprintln("{}: no temperature source matches the config", t->name.id);
      (void)sys::refresh(*t, now);
      if (t->path && !t->reading) eprintln("{}: cannot read {}", t->name.id, *t->path);
    }
    if ((std::holds_alternative<modules::Battery>(m) || std::holds_alternative<modules::Backlight>(m)) && !uevents) {
      uevents = sys::uevent_socket();
      if (!uevents) eprintln("cannot listen for kernel uevents: battery and backlight update on their interval only");
    }
  }
  for (auto& m : bar->modules) {
    if (auto* c = std::get_if<modules::Clock>(&m)) modules::update_clock(*c, wall_seconds());
    if (auto* c = std::get_if<modules::Custom>(&m)) act(*c, c->script.begin(now), now);
  }

  std::vector<wl::Pool> pools;
  bool stale = true;  // a module changed: every bar redraws
  // What each output last showed, in its buffer pixels, so a click finds the module drawn there.
  struct Shown {
    std::uint32_t output, scale120;
    layout::Widget root;    // laid out, in buffer pixels
    layout::Widget styled;  // the cascaded tree it was drawn from, to tell whether a redraw changes anything
  };
  std::vector<Shown> shown;
  // The module under the pointer and its tooltip; open once the delay has passed.
  struct Tip {
    std::uint32_t output;
    std::size_t module;
    std::int32_t x, width;  // logical, the module's border box
    std::string text;
    bool open = false;
  };
  std::optional<Tip> tip;
  const auto tip_style = draw::tooltip_style(*sheet);
  constexpr long hover_delay_ms = 500;  // GTK's tooltip delay, which Waybar has
  const auto arm_hover = [&](long ms) {
    const itimerspec t{{0, 0}, {ms / 1000, (ms % 1000) * 1'000'000}};
    ::timerfd_settime(hover_timer.get(), 0, &t, nullptr);
  };
  // Opens, resizes or closes the tooltip for its current text.
  const auto show_tip = [&] {
    if (!tip || !tip->open) return;
    auto text = modules::tooltip_text(*bar, tip->module, wl.connector(tip->output), wall_seconds());
    if (text == tip->text && wl.tooltip_shown(tip->output)) return;
    tip->text = std::move(text);
    if (tip->text.empty()) {
      wl.hide_tooltip(tip->output);
      return;
    }
    const auto [w, h] = draw::tooltip_size(tip->text, tip_style, 120, fonts);
    wl.show_tooltip(tip->output, tip->x, tip->width, w, h);
  };
  // Follows the pointer: a new module restarts the delay, leaving a module closes its tooltip.
  const auto follow_hover = [&] {
    std::optional<Tip> next;
    std::optional<std::pair<std::uint32_t, layout::Hovered>> now_hovered;
    if (const auto h = wl.hover())
      if (const auto s = std::ranges::find(shown, h->output, &Shown::output); s != shown.end())
        if (const auto* w = layout::hit_widget(s->root, draw::px(h->x, s->scale120)); w && w->module) {
          const auto logical = [&](std::int32_t v) { return static_cast<std::int32_t>(std::int64_t{v} * 120 / s->scale120); };
          next = Tip{h->output, *w->module, logical(w->x + w->style.margin.left),
                     logical(w->width - w->style.margin.left - w->style.margin.right), {}, false};
          now_hovered = {h->output, layout::Hovered{*w->module, w->workspace}};
        }
    if (now_hovered != hovered) {
      hovered = now_hovered;
      if (hover_styles) stale = true;  // :hover rules restyle what moved under the pointer
    }
    if (next && tip && next->output == tip->output && next->module == tip->module) return;
    if (tip) wl.hide_tooltip(tip->output);
    tip = std::move(next);
    arm_hover(tip ? hover_delay_ms : 0);
  };
  std::array<std::uint8_t, 8192> buf{};
  for (;;) {
    if (stale) {
      stale = false;
      // Only bars whose content differs from what they show; a configure or new output marks its own.
      for (const auto& s : shown)
        if (styled_tree(wl.connector(s.output), s.output) != s.styled) wl.invalidate(s.output);
      show_tip();  // a changed module changes its tooltip too
    }
    bool redrew_bar = false;
    for (const auto& t : wl.targets()) {
      const auto same = [&](const wl::Pool& p) { return p.output == t.output && p.tooltip == t.tooltip; };
      if (t.new_pool) {
        std::erase_if(pools, same);
        auto p = wl::make_pool(t.output, t.pool_size);
        if (!p) {
          eprintln("cannot allocate {} bytes of shared memory", t.pool_size);
          if (!t.tooltip) return 1;
          wl.hide_tooltip(t.output);  // the bar goes on without it; the next hover tries again
          if (tip) tip->open = false;
          continue;
        }
        p->tooltip = t.tooltip;
        pools.push_back(std::move(*p));
      }
      const auto pool = std::ranges::find_if(pools, same);
      const auto frame = pool->map.bytes().subspan(t.offset, t.pool_size / 2);
      std::span<std::uint32_t> px{reinterpret_cast<std::uint32_t*>(frame.data()), frame.size() / 4};
      paint::Canvas canvas{px, t.width, t.height};
      if (t.tooltip) {
        draw::draw_tooltip(canvas, tip && tip->output == t.output ? std::string_view{tip->text} : std::string_view{}, tip_style,
                           t.scale120, fonts);
      } else {
        auto styled = styled_tree(wl.connector(t.output), t.output);
        auto laid_out = draw::frame(canvas, styled, t.scale120, bar->settings.spacing, bar->settings.fixed_center, fonts);
        std::erase_if(shown, [&](const Shown& s) { return s.output == t.output; });
        shown.push_back({t.output, t.scale120, std::move(laid_out), std::move(styled)});
        redrew_bar = true;
      }
      wl.present(t, pool->fd.get());
    }
    // The layout may have moved under a resting pointer: the tooltip follows what is now there.
    if (redrew_bar) follow_hover();
    if (!wl::flush(sock.get(), wl.take())) {
      eprintln("lost the Wayland connection");
      return 1;
    }
    std::erase_if(pools, [&](const wl::Pool& p) { return !wl.alive(p.output) || (p.tooltip && !wl.tooltip_shown(p.output)); });
    std::erase_if(shown, [&](const Shown& s) { return !wl.alive(s.output); });

    // Two timers: the clock's tick on the wall clock (a clock change cancels it, so the tick
    // follows), and every interval on the boot clock, which never jumps.
    const std::time_t wall = wall_seconds();
    std::time_t tick = wall + 3600;
    now = boot_seconds();
    std::time_t due = now + 3600;
    for (const auto& m : bar->modules) {
      if (const auto* c = std::get_if<modules::Clock>(&m)) tick = std::min(tick, c->seconds ? wall + 1 : (wall / 60 + 1) * 60);
      if (const auto* c = std::get_if<modules::Custom>(&m)) due = std::min(due, c->script.due().value_or(due));
      if (const auto* b = std::get_if<modules::Battery>(&m)) due = std::min(due, b->next_read);
      if (const auto* x = std::get_if<modules::Cpu>(&m)) due = std::min(due, x->next_read);
      if (const auto* x = std::get_if<modules::Memory>(&m)) due = std::min(due, x->next_read);
      if (const auto* x = std::get_if<modules::Thermometer>(&m)) due = std::min(due, x->next_read);
      if (const auto* x = std::get_if<modules::Network>(&m)) due = std::min(due, x->next_read);
      if (const auto* x = std::get_if<modules::Pulseaudio>(&m); x && !x->sock) due = std::min(due, x->next_retry);
      if (const auto* b = std::get_if<modules::Backlight>(&m); b && b->next_read) due = std::min(due, b->next_read);
    }
    const itimerspec at_tick{{0, 0}, {std::max(tick, wall + 1), 0}};
    ::timerfd_settime(timer.get(), TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET, &at_tick, nullptr);
    const itimerspec at_due{{0, 0}, {std::max(due, now + 1), 0}};
    ::timerfd_settime(interval_timer.get(), TFD_TIMER_ABSTIME, &at_due, nullptr);

    std::vector<pollfd> fds{{sock.get(), POLLIN, 0}, {sigfd.get(), POLLIN, 0}, {timer.get(), POLLIN, 0},
                            {niri_events.get(), POLLIN, 0}, {uevents.get(), POLLIN, 0}, {hover_timer.get(), POLLIN, 0},
                            {interval_timer.get(), POLLIN, 0}};
    std::vector<std::size_t> owners;
    // Network sockets come after the scripts' pipes; each entry: (module, is_genl).
    std::vector<std::pair<std::size_t, bool>> net_owners;
    for (std::size_t i = 0; i < bar->modules.size(); ++i)
      if (const auto* c = std::get_if<modules::Custom>(&bar->modules[i]); c && c->child && c->child->out() >= 0)
        fds.push_back({c->child->out(), POLLIN, 0}), owners.push_back(i);
    const std::size_t pulse_base = fds.size();
    std::vector<std::size_t> pulse_owners;
    for (std::size_t i = 0; i < bar->modules.size(); ++i)
      if (const auto* p = std::get_if<modules::Pulseaudio>(&bar->modules[i]); p && p->sock)
        fds.push_back({p->sock.get(), POLLIN, 0}), pulse_owners.push_back(i);
    const std::size_t net_base = fds.size();
    for (std::size_t i = 0; i < bar->modules.size(); ++i)
      if (const auto* n = std::get_if<modules::Network>(&bar->modules[i])) {
        if (n->live->rt) fds.push_back({n->live->rt.get(), POLLIN, 0}), net_owners.emplace_back(i, false);
        if (n->live->genl) fds.push_back({n->live->genl.get(), POLLIN, 0}), net_owners.emplace_back(i, true);
      }
    if (::poll(fds.data(), fds.size(), -1) < 0) {
      if (errno == EINTR) continue;
      eprintln("poll: {}", std::strerror(errno));
      return 1;
    }

    if (fds[0].revents & (POLLIN | POLLHUP | POLLERR)) {
      const auto n = ::recv(sock.get(), buf.data(), buf.size(), MSG_DONTWAIT);
      if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) {
        eprintln("the compositor closed the connection");
        return 1;
      }
      if (n > 0) wl.receive(std::span{buf}.first(static_cast<std::size_t>(n)));
      if (wl.phase() == wl::Phase::failed) {
        eprintln("{}", wl.error());
        return 1;
      }
      follow_hover();
      for (const auto& in : wl.take_input()) {
        // A button press closes the tooltip, as GTK's does; it comes back when the pointer moves on.
        const bool press = in.input == wl::Input::left || in.input == wl::Input::middle || in.input == wl::Input::right ||
                           in.input == wl::Input::back || in.input == wl::Input::forward;
        if (press && tip && tip->open) wl.hide_tooltip(tip->output), tip->open = false, arm_hover(0);
        const auto s = std::ranges::find(shown, in.output, &Shown::output);
        if (s == shown.end()) continue;
        const auto* hit = layout::hit_widget(s->root, draw::px(in.x, s->scale120));
        if (!hit || !hit->module) continue;
        if (hit->workspace) {
          // Waybar focuses on any button press over a workspace; scrolling does nothing.
          const bool button = in.input == wl::Input::left || in.input == wl::Input::middle ||
                              in.input == wl::Input::right || in.input == wl::Input::back ||
                              in.input == wl::Input::forward;
          if (button && !niri::act(niri::focus_workspace(*hit->workspace)))
            eprintln("cannot reach niri to focus a workspace");
          continue;
        }
        const auto module = hit->module;
        const auto r = modules::respond(*bar, *module, in.input);
        if (press && !r.clock_action.empty() && tip) tip->open = true;  // the clock's actions act on its tooltip
        if (r.command && !launch(*r.command)) eprintln("cannot run: {}", *r.command);
        if (!r.clock_action.empty())
          if (auto* c = std::get_if<modules::Clock>(&bar->modules[*module]);
              c && modules::clock_action(r.clock_action, c->view, c->on_scroll))
            stale = true;  // the calendar in its tooltip changed
        if (r.volume_step != 0)
          if (auto* p = std::get_if<modules::Pulseaudio>(&bar->modules[*module]); p && p->sock &&
              !pulse::send_all(p->sock.get(), p->client.scroll(r.volume_step, p->cfg.max_volume.value_or(100))))
            p->sock = Fd{}, p->next_retry = boot_seconds() + 2, stale = true;  // a partial request leaves the stream unusable
        if (r.rerun)
          if (auto* c = std::get_if<modules::Custom>(&bar->modules[*module])) act(*c, c->script.rerun(), boot_seconds());
      }
    }

    for (std::size_t k = 0; k < owners.size(); ++k)
      if (fds[7 + k].revents & (POLLIN | POLLHUP | POLLERR))
        if (auto* c = std::get_if<modules::Custom>(&bar->modules[owners[k]]); c && drain(*c)) stale = true;

    if (fds[3].revents & (POLLIN | POLLHUP | POLLERR)) {
      std::array<char, 8192> text{};
      for (;;) {
        const auto n = ::recv(niri_events.get(), text.data(), text.size(), MSG_DONTWAIT);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) break;
        if (n <= 0) {
          eprintln("niri closed its event stream: the niri modules stop updating");
          niri_events = Fd{};
          break;
        }
        for (const auto& line : niri_lines.feed({text.data(), static_cast<std::size_t>(n)}))
          if (niri::apply(bar->niri, line) == niri::Applied::changed) stale = true;
      }
    }

    for (std::size_t k = 0; k < pulse_owners.size(); ++k) {
      if (!(fds[pulse_base + k].revents & (POLLIN | POLLHUP | POLLERR))) continue;
      auto* p = std::get_if<modules::Pulseaudio>(&bar->modules[pulse_owners[k]]);
      if (!p) continue;
      std::array<std::uint8_t, 8192> in{};
      const auto n = ::recv(p->sock.get(), in.data(), in.size(), MSG_DONTWAIT);
      if (n < 0 && (errno == EAGAIN || errno == EINTR)) continue;
      const bool lost = n <= 0 ||
                        !pulse::send_all(p->sock.get(), p->client.receive(std::span{in}.first(static_cast<std::size_t>(n)))) ||
                        p->client.phase() == pulse::Phase::failed;
      if (lost) {
        // pipewire-pulse restarting closes the socket: hide, and come back when it does.
        if (p->client.phase() == pulse::Phase::failed)
          eprintln("{}: protocol error: {}", p->name.id, p->client.error());
        p->sock = Fd{};
        p->next_retry = boot_seconds() + 2;
        stale = true;
      } else if (p->client.revision() != p->shown) {
        p->shown = p->client.revision();
        stale = true;
      }
    }

    for (std::size_t k = 0; k < net_owners.size(); ++k) {
      if (!(fds[net_base + k].revents & POLLIN)) continue;
      auto* n = std::get_if<modules::Network>(&bar->modules[net_owners[k].first]);
      if (!n) continue;
      if (net_owners[k].second) n->live->on_genl();
      else n->live->on_rt();
      if (n->live->client.state().changed) {
        n->live->client.state().changed = false;
        stale = true;
      }
    }

    if (fds[5].revents & POLLIN) {
      std::uint64_t expirations = 0;
      (void)::read(hover_timer.get(), &expirations, sizeof expirations);
      if (tip && !tip->open) {
        tip->open = true;
        show_tip();
      }
    }

    if (fds[4].revents & POLLIN) {
      std::array<char, 8192> msg{};
      bool power = false, light = false, replugged = false, overrun = false;
      for (;;) {
        const auto n = ::recv(uevents.get(), msg.data(), msg.size(), MSG_DONTWAIT);
        if (n < 0 && errno == EINTR) continue;
        // Dropped events (ENOBUFS) may have been either kind: reread both.
        if (n < 0 && errno == ENOBUFS) overrun = true;
        if (n <= 0) break;
        const auto e = sys::parse_uevent({msg.data(), static_cast<std::size_t>(n)});
        if (!e) continue;
        power = power || e->subsystem == "power_supply";
        light = light || e->subsystem == "backlight";
        replugged = replugged || (e->subsystem == "power_supply" && e->action != "change");
      }
      power = power || overrun, light = light || overrun, replugged = replugged || overrun;
      now = boot_seconds();
      for (auto& m : bar->modules) {
        if (auto* b = std::get_if<modules::Battery>(&m); b && power) {
          if (replugged) sys::locate(*b);
          if (sys::refresh(*b, now)) stale = true;
        }
        if (auto* b = std::get_if<modules::Backlight>(&m); b && light && sys::refresh(*b, now)) stale = true;
      }
    }

    if (fds[2].revents & POLLIN) {
      std::uint64_t expirations = 0;
      (void)::read(timer.get(), &expirations, sizeof expirations);  // ECANCELED after a clock change: re-armed below
      ::tzset();  // localtime_r keeps the zone it first read; a timezone change takes effect here
      const std::time_t wall_now = wall_seconds();
      for (auto& m : bar->modules) {
        if (auto* c = std::get_if<modules::Clock>(&m)) {
          const auto before = c->text;
          modules::update_clock(*c, wall_now);
          if (c->text != before) stale = true;
        }
      }
    }

    if (fds[6].revents & POLLIN) {
      std::uint64_t expirations = 0;
      (void)::read(interval_timer.get(), &expirations, sizeof expirations);
      now = boot_seconds();
      for (auto& m : bar->modules) {
        if (auto* b = std::get_if<modules::Battery>(&m); b && b->next_read <= now && sys::refresh(*b, now)) stale = true;
        if (auto* x = std::get_if<modules::Cpu>(&m); x && x->next_read <= now && sys::refresh(*x, now)) stale = true;
        if (auto* x = std::get_if<modules::Memory>(&m); x && x->next_read <= now && sys::refresh(*x, now)) stale = true;
        if (auto* x = std::get_if<modules::Thermometer>(&m); x && x->next_read <= now && sys::refresh(*x, now)) stale = true;
        if (auto* p = std::get_if<modules::Pulseaudio>(&m); p && !p->sock && p->next_retry <= now) connect_pulse(*p, now, false);
        if (auto* x = std::get_if<modules::Network>(&m); x && x->next_read <= now) {
          x->live->sample();  // bandwidth always moves, so the label is redrawn each interval
          x->next_read = now + x->cfg.interval.value_or(60);
          stale = true;
        }
        if (auto* b = std::get_if<modules::Backlight>(&m); b && b->next_read && b->next_read <= now && sys::refresh(*b, now))
          stale = true;
        if (auto* c = std::get_if<modules::Custom>(&m)) act(*c, c->script.tick(now), now);
      }
    }

    if (fds[1].revents & POLLIN) {
      signalfd_siginfo si{};
      while (::read(sigfd.get(), &si, sizeof si) == sizeof si) {
        const int s = static_cast<int>(si.ssi_signo);
        if (s == SIGINT || s == SIGTERM || s == SIGHUP) return 0;
        if (s == SIGCHLD) {
          int status = 0;
          pid_t pid = 0;
          while ((pid = ::waitpid(-1, &status, WNOHANG)) > 0) {
            for (auto& m : bar->modules) {
              auto* c = std::get_if<modules::Custom>(&m);
              if (!c || !c->child || c->child->pid() != pid) continue;
              c->child->reaped();
              // Output still in the pipe comes first: a script may exit before its last line is read.
              if (drain(*c)) stale = true;
              if (c->script.exited(WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status))) stale = true;
              if (!c->script.running()) c->child.reset();
            }
          }
          continue;
        }
        for (auto& m : bar->modules)
          if (auto* c = std::get_if<modules::Custom>(&m); c && c->cfg.signal && s == SIGRTMIN + *c->cfg.signal)
            act(*c, c->script.rerun(), boot_seconds());
      }
    }
  }
}
