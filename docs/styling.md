---
title: Styling
nav_order: 5
---

# Styling
{: .no_toc }

1. TOC
{:toc}

niri-bar reads `style.css`, the GTK-CSS that Waybar uses, and implements the part of
it that real Waybar stylesheets rely on. Anything else is reported with its line and
column and ignored, so a stylesheet never fails silently.

## The widget tree

Every bar is this tree; selectors match it the way they match GTK's widgets in Waybar:

```
window#niri-bar                      the bar; .empty .solo .battery-<state> from modules
├── box#modules-left
│   ├── box#workspaces
│   │   └── button.focused.active    one per workspace, #niri-workspace-<value>
│   │       └── label
│   └── label#window
├── box#modules-center
│   └── label#clock
└── box#modules-right
    ├── label#network.wifi
    ├── box#hardware                 a group
    │   ├── label#cpu
    │   └── label#memory
    ├── label#custom-crypto.stale    custom/crypto with a class from its script
    └── label#battery.discharging.warning
```

The tooltip is its own tree: `tooltip` holding one `label`.

Rename `#waybar` to `#niri-bar` when you copy a Waybar stylesheet.

## Selectors

| Selector | Example |
|---|---|
| element | `label`, `button`, `box`, `window`, `tooltip` |
| id | `#clock` |
| class | `.critical` |
| universal | `*` |
| compound | `label#battery.critical` |
| descendant | `#workspaces button` |
| child | `#workspaces > button` |
| `:hover` | `#workspaces button:hover` (the widget under the pointer and every box around it) |
| `:not(...)` | `#battery.critical:not(.charging)` |
| list | `#cpu, #memory` |

Specificity and source order decide between rules, as in CSS. Other pseudo-classes
(`:first-child`, `:focus`...) are an error, naming the selector.

## Properties

| Property | Values |
|---|---|
| `color` | a colour |
| `background-color` | a colour |
| `background-image` | `none`, or `linear-gradient([to top/bottom/left/right,] colour, colour)` |
| `background` | a colour or a gradient |
| `border` | `<width> [solid] <colour>`, any order |
| `border-top`, `border-right`, `border-bottom`, `border-left` | the same, for one side |
| `border-width`, `border-<side>-width` | 1 to 4 lengths |
| `border-color`, `border-<side>-color` | colours |
| `border-radius` | a length; all four corners rounded and anti-aliased |
| `margin`, `margin-<side>` | 1 to 4 lengths; may be negative |
| `padding`, `padding-<side>` | 1 to 4 lengths |
| `min-width` | a length |
| `font-family` | a comma-separated list; the first installed family wins |
| `font-size` | 1px to 1000px |
| `font-weight` | `normal`, `bold`, or 100-1000 |

Lengths are in `px` (`0` may go without a unit). `color`, `font-*` inherit from the
parent; everything else does not.

**Colours:** `#rgb`, `#rgba`, `#rrggbb`, `#rrggbbaa`, `rgb()`, `rgba()` (alpha 0-1),
`transparent`, `black`, `white`, and `@name` for a colour declared with
`@define-color name value;`.

**Ignored without a warning**, because GTK themes use them everywhere and niri-bar does
not animate: `transition*`, `animation*`, `-gtk-*`, `box-shadow: none`,
`text-shadow: none`, `@keyframes`.

**Not supported** (a warning each): `opacity`, real `box-shadow` and `text-shadow`,
`@import`, `!important` (the declaration is used, the `!important` is not), and any
property not listed above.

## Fonts

Fonts are TrueType (`.ttf`) files, found in `$XDG_DATA_HOME/fonts`
(`~/.local/share/fonts` when unset), then each `$XDG_DATA_DIRS` entry's `fonts/`
(`/usr/local/share/fonts` and `/usr/share/fonts` when unset), searched recursively.
There is no fontconfig: `font-family` names a family exactly as the font file does,
case insensitively (`'JetBrainsMono Nerd Font Propo'`). OpenType CFF (`.otf`), bitmap
and collection (`.ttc`) files are skipped.

Weight matching follows CSS: an exact match, else the nearest weight in the direction
CSS prescribes. Italic comes from the markup's `<i>` or `style='italic'`.

{: .note }
Text is drawn with grayscale anti-aliasing and no hinting, left to right, one glyph
per character. Scripts that need shaping (Arabic, Devanagari) and colour emoji are
not drawn correctly. The first installed family in `font-family` draws every
character; there is no per-glyph fallback, so pick a font that has your icons (a Nerd
Font) as the first family.

## Tooltips

Tooltips are styled by `tooltip` (the box) and `tooltip label` (the text). niri-bar
starts from a dark default and lays your rules over it:

```css
tooltip { background-color: rgba(30, 30, 30, 0.9); color: #ffffff; border-radius: 4px; padding: 6px; }
```

See [Tooltips]({{ site.baseurl }}{% link tooltips.md %}).

## Example

```css
@define-color bg  #1e1e2e;
@define-color fg  #cdd6f4;
@define-color red #f38ba8;

* { font-family: 'JetBrainsMono Nerd Font Propo'; font-size: 14px; }

window#niri-bar { background-color: @bg; color: @fg; border-bottom: 1px solid #313244; }

#workspaces button         { padding: 0px 6px; }
#workspaces button.focused { background-color: #313244; border-radius: 6px; }
#workspaces button:hover   { color: #89b4fa; }

#clock, #battery, #network { padding: 0px 10px; }
#battery.critical:not(.charging) { color: @red; font-weight: bold; }
```

The [gallery]({{ site.baseurl }}{% link gallery.md %}) has six complete stylesheets.
