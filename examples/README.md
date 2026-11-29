# Example bars

Six complete bars. Each one uses every standard module: workspaces, window title,
language, clock with calendar, network, pulseaudio, backlight, cpu, memory,
temperature, battery, groups and custom scripts. `tests/examples_test.cpp` checks at
compile time that every config and stylesheet here loads with no errors and no warnings.

| Bar | Idea |
|-----|------|
| [brutalist](brutalist/) | Raw concrete: black slabs on white, safety yellow, 3px rules, no curves |
| [synthwave](synthwave/) | 1986: sunset gradient, chrome pills with neon rims, a year calendar |
| [paper](paper/) | A printed almanac: cream stock, serif ink, roman-numeral workspaces |
| [terminal](terminal/) | A phosphor CRT on the bottom edge: green on black, `[brackets]`, a prompt |
| [aurora](aurora/) | Floating frosted islands over a transparent bar, polar greens |
| [tide](tide/) | The sea at night, built around a moon-and-tide script in the centre |

## Trying one

```sh
niri-bar -c examples/synthwave/config.jsonc -s examples/synthwave/style.css
```

To check one without starting a bar:

```sh
niri-bar-check examples/synthwave/config.jsonc examples/synthwave/style.css
```

To install one, copy both files to `~/.config/niri-bar/` as `config.jsonc` (or
`config`) and `style.css`.

## Fonts

Most bars use **JetBrainsMono Nerd Font Propo** for their icons. *paper* uses
**Kreon** (falling back to Liberation Serif), *aurora* uses **Inter**, and *tide*
uses **Atkinson Hyperlegible**. A family that isn't installed falls through to the
next one in `font-family`.

## Scripts

- *brutalist* (`custom/uptime`) and *terminal* (`custom/prompt`, `custom/load`)
  only use coreutils.
- *tide* expects a script that prints one JSON line per change, as described at the
  top of its config.
