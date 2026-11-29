<div align="center">

# niri-bar

**The lightest status bar, made strictly for [niri](https://github.com/YaLTeR/niri).**

Your Waybar config. A fraction of the cost. Nothing else.

[Documentation](https://seamanticus.github.io/niri-bar/) |
[Install](https://seamanticus.github.io/niri-bar/install/) |
[Migrate from Waybar](https://seamanticus.github.io/niri-bar/migrating/) |
[Gallery](https://seamanticus.github.io/niri-bar/gallery/)

<!-- screenshot: docs/assets/gallery/synthwave.png -->

</div>

---

A status bar is the one program on your screen that never closes. It runs for every
minute you are logged in, on battery and off, and it should cost close to nothing.
Most bars are general-purpose toolkits that happen to draw a strip of text: they bring a
widget toolkit, a font stack, a dozen protocol libraries and twenty threads to tell you
the time.

**niri-bar does one thing: it is the status bar for niri.** It reads the Waybar `config`
and `style.css` you already have, draws the same bar, and gets out of the way.

## The numbers

Measured side by side on the same machine, with **the same config and the same
stylesheet**, idle:

| | **niri-bar** | Waybar |
|---|---:|---:|
| Private memory | **0.8 MB** | 11.9 MB |
| Proportional memory (PSS) | **4.6 MB** | 33.1 MB |
| Idle CPU | **0.12 %** | 0.18 - 0.30 % |
| Threads | **1** | 20 |
| Wake-ups per minute | **85** | 197 - 547 |
| Binary | **~500 KB** | 3.3 MB |
| Shared libraries | **5** | 115 |

Fifteen times less memory it owns, one thread instead of twenty, a CPU that is left
alone to sleep. [How these were measured](https://seamanticus.github.io/niri-bar/benchmarks/),
with the scripts to measure your own.

## Why it is this small

- **Only niri.** No compositor abstraction, no detection, no backends. Workspaces, the
  focused window and the keyboard layout arrive on niri's own event stream, pushed as
  they change.
- **Zero dependencies.** It links the C and C++ runtimes and nothing else: no GTK, no
  Cairo, no Pango, no FreeType, no fontconfig, no libwayland, no udev, no libpulse,
  no D-Bus. The Wayland wire protocol, a TrueType rasteriser, the CSS and markup
  parsers, the PulseAudio protocol and netlink are part of niri-bar, each doing exactly
  what a bar needs and no more.
- **One thread, one `poll()`.** The compositor, niri, PulseAudio, netlink, kernel
  uevents, timers and your scripts are all file descriptors in a single loop. When
  nothing changes, niri-bar is asleep.
- **It draws only what changed.** A module that ticks without changing its text costs a
  comparison, not a frame.
- **It asks the kernel, not a daemon.** Battery and backlight from sysfs with uevents,
  network from rtnetlink and nl80211, volume straight from the PulseAudio socket.

## Why you can trust it

- **Pure C++26**, built with GCC 16. Reflection reads the config into typed structs, so
  a key cannot be misspelled in two places.
- **If it compiles, it passed.** The test suite is over 400 `static_assert`s evaluated by
  the compiler: the parsers, the format engine, the calendar (checked against Python's
  `datetime`), the layout, the rasteriser, pixel blending (proven exhaustively against
  the reference formula), every protocol client fed recorded bytes, and every example
  config in the repository.
- **Deterministic.** Exact decimal arithmetic for every number on the bar, integer
  arithmetic for every pixel. The same inputs draw the same bar on every machine.
- **No exceptions, no surprises.** Every failure is a value; every resource is owned;
  every socket to another process is non-blocking, so nothing it talks to can freeze it.
- **Loud about what it ignores.** A config key, format field or CSS property it will not
  use is reported with its file, line and column. A typo is an error, not a blank module.

## Your config, unchanged

```jsonc
{
    "position": "top",
    "modules-left":  ["niri/workspaces", "niri/window"],
    "modules-right": ["pulseaudio", "network", "group/hardware", "battery", "clock"],

    "clock": {
        "format": "{:%a %d  %H:%M}",
        "tooltip-format": "<span size='11pt'>{calendar}</span>",
        "actions": { "on-scroll-up": "shift_up", "on-scroll-down": "shift_down" }
    },
    "battery": {
        "states": { "warning": 30, "critical": 15 },
        "format": "{icon} {capacity}%",
        "format-icons": ["", "", "", "", ""]
    }
}
```

JSONC with comments, `format-*` and `states`, `format-icons`, `min-length` and
`max-length`, tooltips with the Waybar calendar, `on-click` and scroll actions,
`custom/*` scripts with signals and JSON output, groups, Pango markup, and the GTK-CSS
that real bars use: gradients, rounded borders, `@define-color`, `:hover`, `:not()`.

Modules: `niri/workspaces`, `niri/window`, `niri/language`, `clock`, `battery`,
`backlight`, `cpu`, `memory`, `temperature`, `network`, `pulseaudio`, `custom/*`,
`group/*`.

## Quick start

Requires **GCC 16** and **CMake 3.30**. Nothing else.

```sh
git clone https://github.com/seamanticus/niri-bar && cd niri-bar
cmake -B build && cmake --build build          # building runs the test suite
sudo cmake --install build

mkdir -p ~/.config/niri-bar
cp ~/.config/waybar/config    ~/.config/niri-bar/config.jsonc
cp ~/.config/waybar/style.css ~/.config/niri-bar/style.css
sed -i 's/#waybar/#niri-bar/g' ~/.config/niri-bar/style.css

niri-bar-check ~/.config/niri-bar/config.jsonc ~/.config/niri-bar/style.css
```

Then in `~/.config/niri/config.kdl`:

```kdl
spawn-at-startup "niri-bar"
```

Or start from one of the [six example bars](examples/): brutalist, synthwave, paper,
terminal, aurora and tide.

## What it will not do

A tray, MPRIS, Bluetooth and power profiles live on D-Bus; animations wake the CPU
sixty times a second; complex text shaping needs HarfBuzz; other compositors need
other bars. niri-bar leaves these out on purpose, and a `custom/*` script bridges
most of them. [Design](https://seamanticus.github.io/niri-bar/design/) explains each choice.

## Repository

| Path | |
|---|---|
| `src/` | the bar: `main.cpp` and header-only components, most of them `constexpr` |
| `tests/` | compile-time test suite; `tests/data/` holds a real Waybar config and stylesheet |
| `examples/` | six complete bars, validated at build time |
| `docs/` | the documentation site (GitHub Pages) |
| `bench/` | `measure.sh` (side by side with Waybar) and `profile.sh` (perf and strace) |
| `tools/` | `niri-bar-check`, and probes for the rasteriser, Wayland and PulseAudio |
| `protocols/` | the Wayland protocol XML that `src/wl/protocol.hpp` is checked against |

### Developer notes

- `tests/text_fixture.hpp` is generated by `tools/text_fixture.py` (needs `fontTools`): a
  font subset with fontTools' outlines and an independent reference rasterisation.
  Regenerate it after changing the glyph list or the font.
- `tests/wl_protocol_fixture.hpp` is generated from `protocols/` by
  `tools/wl_protocol_fixture.py`; `tests/wl_test.cpp` reflects over every message in
  `src/wl/protocol.hpp` and checks it against the XML.
- Probes: `niri-bar-render FONT PX TEXT > out.pgm` rasterises a line of text,
  `niri-bar-pulse` prints the default devices on every change, `niri-bar-wl FONT TEXT`
  puts a test bar on every output.
- `-DNIRI_BAR_OPT=-O2` builds the bar at another optimisation level, for comparing.
