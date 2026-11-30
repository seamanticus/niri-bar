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
| [niri/workspaces]({{ site.baseurl }}{% link modules/workspaces.md %}) | niri's workspaces as buttons | niri event stream |
| [niri/window]({{ site.baseurl }}{% link modules/window.md %}) | the focused window's title | niri event stream |
| [niri/language]({{ site.baseurl }}{% link modules/language.md %}) | the keyboard layout | niri event stream, xkb registry |
| [clock]({{ site.baseurl }}{% link modules/clock.md %}) | the time, a calendar tooltip | wall clock |
| [battery]({{ site.baseurl }}{% link modules/battery.md %}) | charge, status, time left | `/sys/class/power_supply`, uevents |
| [backlight]({{ site.baseurl }}{% link modules/backlight.md %}) | screen brightness | `/sys/class/backlight`, uevents |
| [cpu]({{ site.baseurl }}{% link modules/cpu.md %}) | usage, load, frequency | `/proc/stat`, `/proc/loadavg`, `/proc/cpuinfo` |
| [memory]({{ site.baseurl }}{% link modules/memory.md %}) | RAM and swap | `/proc/meminfo` |
| [temperature]({{ site.baseurl }}{% link modules/temperature.md %}) | a sensor's temperature | hwmon or thermal zones |
| [network]({{ site.baseurl }}{% link modules/network.md %}) | interface, wifi, addresses, bandwidth | rtnetlink, nl80211, `/proc/net/dev` |
| [pulseaudio]({{ site.baseurl }}{% link modules/pulseaudio.md %}) | volume and mute of the default devices | the PulseAudio protocol (PipeWire's pulse server too) |
| [custom/*]({{ site.baseurl }}{% link modules/custom.md %}) | the output of a script | your script |
| [group/*]({{ site.baseurl }}{% link modules/group.md %}) | other modules in one box | - |

Keys shared by every label module (`format`, `format-icons`, `min-length`,
`max-length`, `tooltip*`, `on-click*`, `on-scroll-*`) are described once on
[Configuration]({{ site.baseurl }}{% link configuration.md %}#keys-every-label-module-accepts).

## Not provided

`tray`, `mpris`, `bluetooth`, `idle_inhibitor`, `power-profiles-daemon`, `privacy`,
`wireplumber`, `disk`, `keyboard-state`, `user`, `image`, `cava`, `upower`, `jack`,
`sndio` and the `hyprland/*`, `sway/*`, `river/*`, `dwl/*` modules are not part of
niri-bar. Most of them need D-Bus or another compositor. A `custom/*` script can
usually cover the gap: see [Scripts]({{ site.baseurl }}{% link scripts.md %}).

Listing a module niri-bar does not have is an error at startup.
