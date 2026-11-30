---
title: Development builds
nav_order: 11
---

# Development and advanced builds
{: .no_toc }

1. TOC
{:toc}

The [Install]({{ site.baseurl }}{% link install.md %}) build makes one thing: the bar, at `-Os` with
link-time optimisation. Everything here is for people who work on niri-bar or want to
tune their build.

## Options

| CMake option | Default | Effect |
|---|---|---|
| `CMAKE_BUILD_TYPE` | `Release` | `Release` (`-O3 -DNDEBUG` for the tools), `Debug` (`-g`, no optimisation), `RelWithDebInfo`, `MinSizeRel`. |
| `NIRI_BAR_DEVELOPER` | `OFF` | Also build the compile-time test suite and the tools below. |
| `NIRI_BAR_OPT` | `-Os` | The optimisation flag for the `niri-bar` target only. It comes after the build type's flags, so it wins. |
| `CMAKE_INSTALL_PREFIX` | `/usr/local` | Where `cmake --install` puts things. |

Use a separate build directory per configuration, so they do not overwrite each other.

## Developer build

```sh
cmake -B build-dev -DNIRI_BAR_DEVELOPER=ON
cmake --build build-dev
```

This builds the bar, every test object and every tool.

### The test suite

Every test is a `static_assert`, so **compiling the tests is running them**: a broken
parser, layout, protocol client or example fails the build, at the line of the failed
check. There is no test runner and nothing to execute. To run one area:

```sh
cmake --build build-dev --target markup_test
```

| Target | Covers |
|---|---|
| `config_test` | the JSONC parser, reflection-based config reading, the bar loader |
| `style_test` | the CSS parser, cascade, specificity, the real stylesheet in `tests/data/` |
| `modules_test` | format strings, script output and lifecycle, icons, layout, hit-testing, `:hover` |
| `markup_test` | the Pango markup subset |
| `calendar_test` | the clock's calendar, against Python's `datetime` |
| `power_test` | battery and backlight logic |
| `system_test` | cpu, memory and temperature |
| `network_test` | rtnetlink and nl80211 messages and the network client |
| `pulse_test` | the PulseAudio protocol client |
| `niri_test` | niri's event stream |
| `wl_test` | the Wayland client, and every message against the protocol XML |
| `text_test` | the TrueType parser and rasteriser, against a reference |
| `paint_test` | pixel blending, proven exhaustively against the reference formula |
| `examples_test` | every config and stylesheet in `examples/` loads without a warning |

Each check is labelled with its strength: `proof: exhaustive`, `evidence: small model`
or `evidence: witnesses`.

### Tools

| Tool | Use |
|---|---|
| `niri-bar-check CONFIG STYLE` | Loads a config and stylesheet as niri-bar would and prints every error and warning; exit status 1 on an error. Good in a dotfiles pre-commit hook. |
| `niri-bar-render FONT PX 'TEXT' > out.pgm` | Rasterises one line of text to an image. |
| `niri-bar-pulse` | Prints the default PulseAudio devices on every change. |
| `niri-bar-wl FONT TEXT` | Puts a test bar on every output. |

`cmake --install build-dev` installs `niri-bar` and `niri-bar-check`; the other tools
stay in the build directory.

### Generated fixtures

- `tests/text_fixture.hpp` comes from `tools/text_fixture.py` (needs `fontTools`): a
  font subset with fontTools' outlines and an independent reference rasterisation.
  Regenerate it after changing the glyph list or the font.
- `tests/wl_protocol_fixture.hpp` comes from `tools/wl_protocol_fixture.py`, from the
  XML in `protocols/`.

## Optimisation levels

The bar spends nearly all its life asleep in `poll()`, so its build is tuned for size.
Measured on the same machine and config:

| `NIRI_BAR_OPT` | Binary | Idle CPU (before the drawing fixes) |
|---|---|---|
| `-Os` (default) | ~500 KB | 0.40 % |
| `-O2` | ~1000 KB | 0.33 % |
| `-O3` | ~1240 KB | 0.28 % |

The CPU column was measured while drawing was still the main cost; since frames that
change nothing are skipped and opaque pixels skip blending, idle CPU is 0.12 % at
`-Os` and the level makes little difference. Other levels:

```sh
cmake -B build-o2 -DNIRI_BAR_OPT=-O2 && cmake --build build-o2
cmake -B build-o1 -DNIRI_BAR_OPT=-O1 && cmake --build build-o1
cmake -B build-native -DNIRI_BAR_OPT="-O2;-march=native" && cmake --build build-native
```

`NIRI_BAR_OPT` is a CMake list: separate several flags with `;`. Link-time
optimisation is always on for the bar.

## Debugging

```sh
cmake -B build-debug -DCMAKE_BUILD_TYPE=Debug -DNIRI_BAR_OPT=-O0
cmake --build build-debug
```

GCC's sanitizers work as usual:

```sh
cmake -B build-asan -DCMAKE_BUILD_TYPE=Debug -DNIRI_BAR_OPT="-O1;-fsanitize=address,undefined" \
      -DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined
cmake --build build-asan --target niri-bar
```

## Profiling

`bench/` has two scripts that read only `/proc` and need no special permissions; see
[Benchmarks]({{ site.baseurl }}{% link benchmarks.md %}).

```sh
bench/measure.sh 120                    # niri-bar and Waybar side by side
bench/profile.sh ./build/niri-bar 60    # perf and strace of an idle bar
```
