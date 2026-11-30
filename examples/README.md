# Example bars

Six complete bars built from the standard modules: workspaces, window title, language,
clock with calendar, network, pulseaudio, backlight, cpu, memory, temperature, battery,
groups, and (in brutalist and terminal) custom scripts. `tests/examples_test.cpp` checks
at compile time that every config and stylesheet here loads with no errors and no warnings.

| Bar | Idea |
|-----|------|
| [brutalist](brutalist/) | Raw concrete: black slabs on white, safety yellow, 3px rules, no curves |
| [synthwave](synthwave/) | 1986: sunset gradient, chrome pills with neon rims, a year calendar |
| [paper](paper/) | A printed almanac: cream stock, serif ink, roman-numeral workspaces |
| [terminal](terminal/) | A phosphor CRT on the bottom edge: green on black, `[brackets]`, a prompt |
| [aurora](aurora/) | Floating frosted islands over a transparent bar, polar greens |
| [tide](tide/) | The sea at night: deep-water gradient, buoy pills, a moonlit clock at the centre |

## Trying one

```sh
niri-bar -c examples/synthwave/config.jsonc -s examples/synthwave/style.css
```

To check one without starting a bar (`niri-bar-check` comes with a developer build,
`-DNIRI_BAR_DEVELOPER=ON`):

```sh
niri-bar-check examples/synthwave/config.jsonc examples/synthwave/style.css
```

To install one, copy both files to `~/.config/niri-bar/` as `config.jsonc` (or
`config`) and `style.css`.

## Fonts

Every bar draws its icons with **JetBrainsMono Nerd Font Propo**. *paper* sets its
text in **Kreon** (else Liberation Serif), *aurora* its window title, clock and layout in
**Inter** (else Liberation Sans), and *tide* its text labels in **Atkinson Hyperlegible**. niri-bar uses the
first *installed* family in `font-family` for every character of a label (there is
no per-glyph fallback), so the examples only give icon-free labels a different face.

## Scripts

*brutalist* (`custom/uptime`) and *terminal* (`custom/prompt`, `custom/load`) only
use coreutils. The other bars run no scripts.
