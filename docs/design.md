---
title: Design
nav_order: 10
has_children: true
---

# Design
{: .no_toc }

1. TOC
{:toc}

niri-bar follows one rule: **do one thing, and do it as well as it can be done.** The
one thing is a status bar for niri, compatible with the Waybar configs people already
have. Everything else follows from taking that rule seriously.

## How it works

<div class="niri-bar-diagram" markdown="0">
{% include diagrams/overview.svg %}
</div>

At startup niri-bar reads its config, stylesheet and fonts once. From then on a single
thread sleeps in `poll()` on every source it listens to. A ready source is handed to a
protocol client that turns bytes into module state; if what a bar shows changed, that
bar is styled, laid out, painted into shared memory and committed to niri. Then the next
deadline is armed and the thread sleeps again.

Each part, closer up:

| Page | Shows |
|---|---|
| [Startup]({{ site.baseurl }}{% link design/startup.md %}) | config, style and fonts loaded; sockets and timers opened |
| [Event loop]({{ site.baseurl }}{% link design/event-loop.md %}) | every file descriptor, its handler and its effect |
| [Rendering]({{ site.baseurl }}{% link design/rendering.md %}) | from a changed module to pixels on screen |
| [Input and tooltips]({{ site.baseurl }}{% link design/input.md %}) | hovering, clicking, scrolling |
| [Modules and sources]({{ site.baseurl }}{% link design/sources.md %}) | where each module's data comes from |

## Why only niri

A bar that supports every compositor needs an abstraction over all of them, and
carries the code for all of them. niri's IPC is a stream of JSON events on a Unix
socket: workspaces, windows, keyboard layouts, all pushed as they change. Reading
that stream directly is a few hundred lines, needs no polling, and cannot drift from
what niri shows.

## Why no dependencies

Waybar links 115 shared libraries: GTK, GLib, Cairo, Pango, HarfBuzz, fontconfig,
libwayland, libudev, libpulse, libnl, sigc++, fmt, spdlog, jsoncpp and their own
dependencies. Each one is code that loads, relocates, allocates and runs at startup,
whether the bar needs it or not, and each is a version to keep compatible.

niri-bar links the C and C++ runtimes and nothing else. In their place:

| Instead of | niri-bar has |
|---|---|
| libwayland | the Wayland wire protocol: 69 messages, checked against the protocol XML at build time |
| GTK, Cairo | a widget tree, a box layout and a software painter (premultiplied ARGB, anti-aliased rounded corners, gradients) |
| Pango, HarfBuzz, FreeType, fontconfig | a TrueType parser and rasteriser, a markup parser, a font directory scan |
| GTK's CSS engine | a CSS parser for the subset bars use, with specificity and inheritance |
| jsoncpp | a JSONC parser, and C++26 reflection that reads it into typed config structs |
| libpulse | the PulseAudio native protocol |
| libnl | rtnetlink and nl80211 messages |
| libudev | the kernel's uevent socket |
| fmt | a formatter for the fmt subset Waybar configs use, in exact decimals |

Each of these does only what a bar needs, which is why the whole program is about
10,000 lines and 500 KB.

## One thread, one loop

Every input is a file descriptor: the Wayland socket, the niri event stream, the
PulseAudio socket, two netlink sockets, the uevent socket, a signalfd, a pipe per
script, and three timerfds (the clock's minute, every module's interval, the tooltip
delay). One `poll()` waits on all of them. When nothing happens, niri-bar is asleep
and uses no CPU at all.

One thread means there are no locks, no data races and no ordering surprises between
threads. Waybar runs about twenty.

Every resource (file descriptors, mappings, child processes) is owned by an object
that releases it, and every socket that talks to another process is non-blocking, so
a peer that stops responding cannot stall the bar.

## Drawing only what changed

A redraw is skipped unless the styled widget tree differs from the one on screen: a
CPU module that ticks every second but shows the same number costs a comparison, not
a frame. Opaque and empty pixels skip the blend arithmetic; colours are converted once
per rectangle, not per pixel.

## Clocks

Intervals run on `CLOCK_BOOTTIME`, which never jumps backwards and counts time
suspended, so modules refresh as soon as the machine wakes. The clock module alone
uses the wall clock, on a timer the kernel cancels whenever the time is set, so it
follows NTP, manual changes and timezone changes immediately.

## Deterministic output

The same inputs draw the same pixels on every machine:

- Numbers are exact decimals, never floating point: `{used:.1f}` and percentages round
  the same way everywhere.
- Text layout, rasterising and blending are integer arithmetic.
- Where Waybar's floating point gives a different answer (network signal strength at
  some dBm values), niri-bar takes the exact one and documents it.

## Checked when it compiles

niri-bar is C++26, built with GCC 16. Nearly all of it is `constexpr`, and the test
suite is a set of `static_assert`s that the compiler evaluates: **if it compiles, the
tests passed.** They cover the JSON and CSS parsers, the format engine, the markup
parser, the calendar against Python's `datetime`, the layout, the rasteriser, the
pixel blending (exhaustively, against the reference formula), every protocol client
fed recorded bytes, and every example config in the repository.

Each check is labelled with how strong it is: `proof: exhaustive` (every value of the
domain), `evidence: small model` or `evidence: witnesses` (chosen cases, including the
edges). Reflection maps config keys to struct members, so a key cannot be misspelled in
two places.

There are no exceptions: every function returns a result or `std::optional` /
`std::expected`, and a broken invariant terminates rather than continuing in an
unknown state.

## What it will not do

- **A tray, MPRIS, Bluetooth, power profiles**: these live on D-Bus, and a D-Bus client
  is a dependency in all but name. Scripts can bridge them.
- **Animations**: a bar that animates wakes up 60 times a second.
- **Complex text shaping and colour emoji**: these need HarfBuzz-scale machinery.
- **Other compositors**: see the top of this page.
