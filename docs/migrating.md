---
title: Migrating from Waybar
nav_order: 9
---

# Migrating from Waybar
{: .no_toc }

1. TOC
{:toc}

Most Waybar setups on niri move over with three changes. Run `niri-bar-check` (from a
[developer build]({{ site.baseurl }}{% link development.md %}#tools)) after
each step: every key or CSS property niri-bar will not use is listed with its line.

## 1. Copy the files

```sh
mkdir -p ~/.config/niri-bar
cp ~/.config/waybar/config    ~/.config/niri-bar/config.jsonc
cp ~/.config/waybar/style.css ~/.config/niri-bar/style.css
```

## 2. Rename

| Waybar | niri-bar |
|---|---|
| `#waybar` in CSS | `#niri-bar` |
| `pkill -SIGRTMIN+N waybar` in commands | `pkill -SIGRTMIN+N niri-bar` |
| `~/.config/waybar/scripts/...` in `exec` | wherever you keep them; nothing requires a path |
| `spawn-at-startup "waybar"` in niri | `spawn-at-startup "niri-bar"` |

```sh
sed -i 's/#waybar/#niri-bar/g' ~/.config/niri-bar/style.css
sed -i 's/SIGRTMIN+\([0-9]*\) waybar/SIGRTMIN+\1 niri-bar/g' ~/.config/niri-bar/config.jsonc
```

## 3. Check

```sh
niri-bar-check ~/.config/niri-bar/config.jsonc ~/.config/niri-bar/style.css
```

and work through what it reports.

## What carries over unchanged

- JSONC with comments and trailing commas.
- `layer`, `position`, `height`, `spacing`, `fixed-center`, `exclusive`, `modules-*`.
- Module names with `#name` suffixes.
- `format`, `format-<state>`, `format-<status>`, `format-icons`, `states`,
  `min-length`, `max-length`, `tooltip`, `tooltip-format*`, `on-click*`, `on-scroll-*`.
- fmt-style fields with fill, alignment, width and precision.
- The clock's `calendar` and `actions`, character for character.
- `custom/*` with `exec`, `interval`, `signal`, `return-type`, `exec-on-event`.
- Groups.
- Pango markup in formats and script output.
- The GTK-CSS that bars use: colours, gradients, borders, radii, margins, padding,
  fonts, `@define-color`, `:hover`, `:not()`, child and descendant selectors.

## What differs

| Area | Waybar | niri-bar |
|---|---|---|
| Bars | a list of bars, per output | one bar object, on every output |
| Orientation | horizontal and vertical | horizontal (`top`, `bottom`) |
| battery | sums all batteries | one battery (`bat`, or the first) |
| network signal | floating-point rounding | exact integers (differs by 1 % at some values) |
| clock first weekday | the locale's | Monday unless `first-day-of-week` says otherwise |
| clock `tz_up`/`tz_down` | cycle timezones | not supported (warning) |
| window `rewrite` | regex rewrites | not supported (warning) |
| Malformed markup | the label shows nothing | the text shows, tags removed |
| Fonts | fontconfig, with fallback | TrueType files by family name, no fallback |
| `SIGUSR1` / `SIGUSR2` | toggle / reload | ignored |
| Animations | CSS transitions | none |

## What is not there

`tray`, `mpris`, `bluetooth`, `idle_inhibitor`, `power-profiles-daemon`,
`wireplumber`, `privacy`, `disk` and the other modules listed on
[Modules]({{ site.baseurl }}{% link modules/index.md %}#not-provided), `include`, `format-alt`, and the
`drawer` group. A `custom/*` script covers most of them; [Scripts]({{ site.baseurl }}{% link scripts.md %})
shows how.
