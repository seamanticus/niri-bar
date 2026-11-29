---
title: Modules
nav_order: 4
has_children: true
permalink: /modules/
---

# Modules

Each module is listed by name in `modules-left`, `modules-center` or `modules-right`,
and configured by a section of the same name. Every module page lists its keys, its
format fields, the CSS id and classes it gets, and where it differs from Waybar.

| Module | Shows | Source |
|---|---|---|
| [niri/workspaces]({% link modules/workspaces.md %}) | niri's workspaces as buttons | niri event stream |
| [niri/window]({% link modules/window.md %}) | the focused window's title | niri event stream |
| [niri/language]({% link modules/language.md %}) | the keyboard layout | niri event stream, xkb registry |
| [clock]({% link modules/clock.md %}) | the time, a calendar tooltip | wall clock |
| [battery]({% link modules/battery.md %}) | charge, status, time left | `/sys/class/power_supply`, uevents |
| [backlight]({% link modules/backlight.md %}) | screen brightness | `/sys/class/backlight`, uevents |
| [cpu]({% link modules/cpu.md %}) | usage, load, frequency | `/proc/stat`, `/proc/loadavg`, `/proc/cpuinfo` |
| [memory]({% link modules/memory.md %}) | RAM and swap | `/proc/meminfo` |
| [temperature]({% link modules/temperature.md %}) | a sensor's temperature | hwmon or thermal zones |
| [network]({% link modules/network.md %}) | interface, wifi, addresses, bandwidth | rtnetlink, nl80211, `/proc/net/dev` |
| [pulseaudio]({% link modules/pulseaudio.md %}) | volume and mute of the default devices | the PulseAudio protocol (PipeWire's pulse server too) |
| [custom/*]({% link modules/custom.md %}) | the output of a script | your script |
| [group/*]({% link modules/group.md %}) | other modules in one box | - |

Keys shared by every label module (`format`, `format-icons`, `min-length`,
`max-length`, `tooltip*`, `on-click*`, `on-scroll-*`) are described once on
[Configuration]({% link configuration.md %}#keys-every-label-module-accepts).

## Not provided

`tray`, `mpris`, `bluetooth`, `idle_inhibitor`, `power-profiles-daemon`, `privacy`,
`wireplumber`, `disk`, `keyboard-state`, `user`, `image`, `cava`, `upower`, `jack`,
`sndio` and the `hyprland/*`, `sway/*`, `river/*`, `dwl/*` modules are not part of
niri-bar. Most of them need D-Bus or another compositor. A `custom/*` script can
usually cover the gap: see [Scripts]({% link scripts.md %}).

Listing a module niri-bar does not have is an error at startup.
