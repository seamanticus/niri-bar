---
title: Markup
nav_order: 6
---

# Markup

Every format string, tooltip and script output is **Pango markup**, the subset that
Waybar configs and scripts use. It is parsed by niri-bar itself.

```jsonc
"format": "<span color='#2299ff'><b>{:%H}</b></span>:<small>{:%M}</small>"
```

## Tags

| Tag | Effect |
|---|---|
| `<b>` | bold (weight 700) |
| `<i>` | italic |
| `<u>` | underline |
| `<s>` | strikethrough |
| `<big>`, `<small>` | one size step larger or smaller (x1.2) |
| `<sub>`, `<sup>` | one step smaller; not raised or lowered |
| `<tt>` | the `monospace` family |
| `<span ...>` | the attributes below |

## span attributes

| Attribute | Aliases | Values |
|---|---|---|
| `color` | `foreground`, `fgcolor` | `#rgb`, `#rrggbb`, `#rrggbbaa`, `#rrrrggggbbbb`, or a CSS colour name |
| `background` | `bgcolor` | the same; a box behind the run |
| `alpha` | `fgalpha` | `0`-`65535`, or a percentage |
| `bgalpha` | | the same, for the background |
| `size` | `font_size` | 1024ths of a point, `11pt`, `14px`, `150%`, `small`, `x-large`..., `smaller`, `larger` |
| `weight` | `font_weight` | `thin` ... `ultraheavy`, or 100-1000 |
| `style` | `font_style` | `normal`, `italic`, `oblique` |
| `font_family` | `face` | a family name |
| `font` | `font_desc` | a description: `"JetBrainsMono Nerd Font Bold Italic 11"` |
| `underline` | | `none`, `single`, `double`, `low`, `error` (all drawn as one line) |
| `strikethrough` | | `true`, `false` |
| `text_transform` | | `none`, `uppercase`, `lowercase`, `capitalize` (ASCII letters) |

Points are at 96 dpi, as GTK draws: `11pt` is 14.67 px. Every size is capped at
1000 px, so script output cannot make a glyph large enough to exhaust memory.

Other Pango attributes (`rise`, `letter_spacing`, `font_features`, `gravity`...) are
accepted and ignored, so markup written for Waybar keeps working.

## Entities

`&amp;` `&lt;` `&gt;` `&quot;` `&apos;`, and numeric `&#169;` `&#xA9;`.

## Escaping

Text niri-bar inserts from outside (window titles, workspace names, network names,
device descriptions, layout names) is escaped before it goes into the markup, so
a window called `<script> & co` shows exactly that.

Script output is **not** escaped: it is markup by design. A script that prints text
it did not write itself should escape `&`, `<` and `>`.

## Malformed markup

GTK shows nothing at all for markup that does not parse. niri-bar shows the text with
its tags removed instead, so a stray `&` or an unclosed tag in a script's output does
not blank the module.
