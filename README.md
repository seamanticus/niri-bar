# niri-bar

The lightest status bar we can make, for [niri](https://github.com/YaLTeR/niri) only.

It reads a Waybar `config` (JSONC) and `style.css`, so an existing Waybar setup
carries over, and it links nothing but libc and libstdc++.

## Goals

- **niri only.** Workspaces, the focused window and the keyboard layout come
  from one `EventStream` connection on `$NIRI_SOCKET`. No other compositor is
  supported.
- **No dependencies.** The Wayland wire protocol, TrueType rasterising, the CSS
  subset, JSONC, the pulse protocol and netlink are implemented here.
- **One thread.** Every source is a file descriptor in one `poll()` loop.
- **Waybar compatible where it is used.** The config keys and CSS features of a
  real Waybar setup are supported; the rest of Waybar is not.

## Non-goals

- Animations and transitions (`animation-*`, `transition`, `@keyframes` are
  ignored).
- A tray, MPRIS, or any D-Bus client.
- Hinted text, complex-script shaping, font fallback chains.
- Other compositors.

## Design decisions

| Area | Decision |
| --- | --- |
| Language | C++26, GCC 16, `-freflection -fcontracts`, no exceptions |
| Config | Waybar JSONC, the same file Waybar reads |
| Style | `style.css`, a parsed subset: `@define-color`, `#id`, `.class`, element, `:not()`, colours, `linear-gradient`, border, `border-radius`, margin, padding, font family/size/weight |
| Scripts | `custom/*` modules run a command and read its output, plain or `return-type: json`, as Waybar does |
| Text | own TrueType reader and anti-aliased rasteriser, glyph cache |
| Fonts | `$XDG_DATA_HOME/fonts` (default `~/.local/share/fonts`), then each `$XDG_DATA_DIRS/fonts` (default `/usr/local/share`, `/usr/share`); matched on the `name` and `OS/2` tables |
| Volume | pulse protocol over the `pipewire-pulse` socket |
| Battery | `/sys/class/power_supply`, kernel uevents for status, `interval` for capacity. `bat` / `adapter` select the supply as in Waybar; if unset, the first `Battery` and the first `Mains`/`USB` supply by name |
| Backlight | `/sys/class/backlight`, `poll()` on `actual_brightness` |
| Network | rtnetlink, nl80211 over genetlink, `/proc/net/dev` |
| Power profile | deferred |

## Cost targets

Estimates, not measurements. They become numbers once a build runs under
niri with the same 15-module config as the comparison below.

| | Waybar | dbar | niri-bar (target) |
| --- | --- | --- | --- |
| Shared libraries | 115 | 4 | 4 (libc, libm, libstdc++, libgcc_s) |
| Binary | 2.1 MB | 7.1 MB | 0.2 - 0.3 MB |
| RSS | 75.2 MB | 15.4 MB | 3 - 4 MB |
| Heap | 20.4 MB | 3.2 MB | < 0.3 MB |
| Threads | 39 | 12 | 1 |

Waybar and dbar figures are from dbar's own benchmark (15 modules, two outputs).

## Roadmap

1. TrueType reader and rasteriser, rendering module strings to a PPM.
2. Pulse protocol client: volume, mute, change events.
3. Wayland wire client, `wl_shm` buffers, a layer-shell surface.
4. JSONC and CSS parsers.
5. Modules: niri, clock, battery, backlight, cpu, memory, temperature,
   network, custom.
6. Tooltips and the calendar in `xdg_popup`s.

## Build

Nothing to build yet. Requires GCC 16 and CMake 3.30 once the first target lands.
