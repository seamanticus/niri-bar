---
title: Configuration
nav_order: 3
---

# Configuration
{: .no_toc }

1. TOC
{:toc}

The config is one JSON object, in Waybar's format. Comments (`//` and `/* */`) and
trailing commas are allowed. Its keys are either **bar settings** (below) or **module
sections** named after a module (`"clock"`, `"custom/crypto"`, `"group/hardware"`).

```jsonc
{
    "position"      : "top",
    "height"        : 27,
    "modules-left"  : ["niri/workspaces", "niri/window"],
    "modules-right" : ["pulseaudio", "battery", "clock"],

    "clock": { "format": "{:%a %d %H:%M}" }
}
```

## Bar settings

| Key | Type | Default | Meaning |
|---|---|---|---|
| `layer` | `"background"` `"bottom"` `"top"` `"overlay"` | `"top"` | The layer-shell layer. `top` sits above windows, `overlay` above fullscreen ones. |
| `position` | `"top"` `"bottom"` | `"top"` | The screen edge. Vertical bars (`left`, `right`) are not supported. |
| `height` | 1-1000 | the text's height | Height in logical pixels. Unset: the tallest label's font height plus its CSS padding, borders and margins. |
| `spacing` | 0-1000 | `0` | Pixels between modules. |
| `fixed-center` | boolean | `true` | Keep `modules-center` centred on the screen, even when the left or right side is wider (it is pushed aside only when it would overlap). `false`: centre it in the space between left and right. |
| `exclusive` | boolean | `true` | Reserve the bar's height, so windows do not go under it. |
| `modules-left` | list of names | `[]` | Modules from the left edge. |
| `modules-center` | list of names | `[]` | Modules in the centre. |
| `modules-right` | list of names | `[]` | Modules ending at the right edge. |

There is **one bar per output**, created as outputs appear and removed as they go.
Every bar shows the same modules; `niri/workspaces` and `niri/window` can be limited
to their own output (see their pages).

A list of bar objects (Waybar's multi-bar form), `output`, `name`, `margin*`, `width`,
`mode`, `ipc` and `include` are not supported. A key that is neither a bar setting nor a
listed module is reported as `section "..." is not in any modules list`.

## Module names

A name in a `modules-*` list picks a module and, optionally, a section:

| Name | Module | CSS id |
|---|---|---|
| `clock` | the clock | `#clock` |
| `clock#utc` | a second clock with its own section `"clock#utc"` | `#clock`, class `.utc` |
| `custom/crypto` | a script | `#custom-crypto` |
| `group/hardware` | a box holding other modules | `#hardware` |
| `niri/workspaces` | niri's workspaces | `#workspaces` |

Everything after `#` names a separate section and becomes a CSS class on the module,
so the same module type can appear more than once with different settings.

A module with no section uses its defaults. A section that no list mentions is a
warning, because it would do nothing.

## Keys every label module accepts

Every module that draws text (all except `niri/workspaces` and groups) reads these:

| Key | Meaning |
|---|---|
| `format` | The text, as a [format string](#format-strings). Each module has its own default. |
| `format-<state>` | The text while a [state](#states) or status applies, e.g. `format-charging`, `format-critical`, `format-muted`. |
| `format-icons` | What `{icon}` shows; see [icons](#icons). |
| `min-length` | Pad the text to at least this many characters (centred, like GTK). |
| `max-length` | Cut the text to at most this many characters, ending in `...` (U+2026). |
| `tooltip` | `false` turns the module's tooltip off. |
| `tooltip-format` | The tooltip's text. Each module has a default; see [Tooltips]({{ site.baseurl }}{% link tooltips.md %}). |
| `tooltip-format-<state>` | The tooltip while a state applies. |
| `on-click`, `on-click-right`, `on-click-middle`, `on-click-backward`, `on-click-forward` | A shell command run on that button. |
| `on-scroll-up`, `on-scroll-down`, `on-scroll-left`, `on-scroll-right` | A shell command run on scroll. |

An unknown key is a warning, with its line and column. Keys are spelled as in Waybar
(`format-alt`, `rotate`, `smooth-scrolling-threshold` and other keys niri-bar does
not implement are reported).

## Format strings

A format string is literal text with **replacement fields** in braces, the syntax of
the `fmt` library that Waybar uses:

| Field | Meaning |
|---|---|
| `{}` | The module's main value (the capacity, the volume, the title...). |
| `{name}` | A named value; each module page lists its fields. |
| `{name:spec}` | The value, formatted by `spec`. |
| `{:%H:%M}` | A time, in `strftime` syntax (clock and battery only). |
| `{{` `}}` | Literal braces. |

`spec` is the fmt subset `[[fill]align][0][width][.precision][f]`:

| Spec | Example | Result |
|---|---|---|
| `>3` | `{usage:>3}` | `  7` |
| `<5` | `{capacity:<5}` | `42   ` |
| `^7` | `{volume:^7}` | `  80   ` |
| `03` | `{usage:03}` | `007` |
| `.1f` | `{used:.1f}` | `11.4` |
| `*>6` | `{percent:*>6}` | `****55` |

Numbers are exact decimals, so `{used:.1f}` always rounds the same way (half away
from zero), on every machine.

**A field a module does not have is an error at startup**, naming the key, line and
column. A typo such as `{capacty}` cannot silently show nothing.

Format strings are [Pango markup]({{ site.baseurl }}{% link markup.md %}): `<b>`, `<span color='#f00'>`
and the rest work in every format. Text that comes from outside (window titles,
network names, device descriptions) is escaped before it is inserted, so a title
containing `<` or `&` shows as written.

## States

Modules with a percentage (battery, backlight, cpu, memory, pulseaudio, network
signal) accept `states`, a map from a name to a threshold:

```jsonc
"battery": {
    "states": { "warning": 30, "critical": 15 },
    "format-critical": "{capacity}% !"
}
```

For the battery and pulseaudio, the active state is the **lowest** threshold the
value is at or below. For the others it is the **highest** threshold the value is at
or above (Waybar's rules). The state's name becomes a CSS class on the module (`.critical`)
and selects `format-<state>` and `tooltip-format-<state>`.

## Icons

`{icon}` shows an entry of `format-icons`:

- **A list** is indexed by the value: with five icons, 0-19 % shows the first,
  20-39 % the second, and so on.
- **An object** is keyed by status or state first (`"charging"`, `"muted"`,
  `"headphone"`...), then `"default"`. Each entry may itself be a list.
- **A string** is always shown.

```jsonc
"format-icons": ["", "", "", "", ""]
"format-icons": { "headphone": "", "default": ["", "", ""] }
```

## Groups

A group draws other modules inside one box, so they can share a background or border:

```jsonc
"modules-right": ["group/hardware"],
"group/hardware": {
    "orientation": "inherit",
    "modules": ["cpu", "memory", "temperature"]
}
```

Groups can nest two deep. `orientation` is accepted for compatibility; groups are
always horizontal. Waybar's `drawer` (expand on hover) is not supported.

## Commands

`on-click*` and `on-scroll-*` commands run as `sh -c COMMAND` in their own process
group, with standard input and output on `/dev/null`. They outlive the bar, so a
terminal opened from a click survives a restart. An empty string (`"on-click": ""`)
does nothing, which is a way of disabling a default action.

Some modules have their own actions instead of commands: the clock's calendar
(`actions`), pulseaudio's volume scroll, and workspace focusing. Their pages have
the details.
