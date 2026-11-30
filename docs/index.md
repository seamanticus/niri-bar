---
title: Home
nav_order: 1
permalink: /
---

# niri-bar

The lightest status bar we know how to make, for [niri](https://github.com/YaLTeR/niri) and nothing else.
{: .fs-6 .fw-300 }

niri-bar reads your existing Waybar `config` and `style.css`, draws the same bar and
uses a fraction of the resources: about **15x less private memory**, **less CPU**,
**one thread** instead of twenty, and **no shared libraries** beyond the C and C++
runtimes.

[Install]({{ site.baseurl }}{% link install.md %}){: .btn .btn-primary .mr-2 }
[Migrate from Waybar]({{ site.baseurl }}{% link migrating.md %}){: .btn .mr-2 }
[Gallery]({{ site.baseurl }}{% link gallery.md %}){: .btn }

---

## At a glance

| | niri-bar | Waybar, same config |
|---|---|---|
| Private memory | 0.8 MB | 11.9 MB |
| Proportional memory (PSS) | 4.6 MB | 33.1 MB |
| Idle CPU | 0.12 % | 0.18-0.30 % |
| Threads | 1 | 20 |
| Wake-ups per minute | 85 | 197-547 |
| Binary | ~500 KB | 3.3 MB |
| Shared libraries | 5 (libc, libm, libstdc++, libgcc_s, ld.so) | 115 |

The method behind these numbers is on [Benchmarks]({{ site.baseurl }}{% link benchmarks.md %}).

## What it is

- **For niri only.** Workspaces, the window title and the keyboard layout come from
  niri's event stream. No IPC abstraction layer, no compositor detection.
- **Waybar-compatible where it counts.** The JSONC config, `format-*` keys, states,
  icons, actions, tooltips, Pango markup and the GTK-CSS that real Waybar setups use.
- **Zero dependencies.** No GTK, no Cairo, no Pango, no libwayland, no fontconfig, no
  udev, no D-Bus. The Wayland wire protocol, the TrueType rasteriser, the CSS and
  markup parsers, the PulseAudio protocol and netlink are part of niri-bar itself.
- **Pure C++26.** Built with GCC 16: reflection reads the config straight into typed
  structs, and over 400 `static_assert`s (several of them exhaustive over every input)
  check the parsers, the layout, the drawing and the protocols every time it compiles.
- **One loop.** Every source (the compositor, niri, PulseAudio, netlink, uevents,
  timers, scripts) is a file descriptor in a single `poll()`. Nothing polls when
  nothing changes.

## What it is not

It does one thing. There is no tray, no MPRIS, no D-Bus client, no animations, no
complex-script text shaping and no support for other compositors. Those are design
decisions, not a to-do list; see [Design]({{ site.baseurl }}{% link design.md %}).

## Where to go next

- [Install]({{ site.baseurl }}{% link install.md %}): build it, run it at niri startup.
- [Configuration]({{ site.baseurl }}{% link configuration.md %}): the bar settings and how modules are listed.
- [Modules]({{ site.baseurl }}{% link modules/index.md %}): every module, every key, every format field.
- [Styling]({{ site.baseurl }}{% link styling.md %}): the CSS that niri-bar understands, and the widget tree it styles.
