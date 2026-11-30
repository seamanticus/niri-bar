---
title: niri/language
parent: Modules
nav_order: 3
---

# niri/language

The active keyboard layout, kept current from niri's event stream.

```jsonc
"niri/language": {
    "format": "<span text_transform='uppercase'>{short}</span>",
    "on-scroll-up":   "niri msg action switch-layout prev",
    "on-scroll-down": "niri msg action switch-layout next"
}
```

## Keys

| Key | Default | Meaning |
|---|---|---|
| `format` | `"{}"` | The text. |

Plus the [label keys]({{ site.baseurl }}{% link configuration.md %}#keys-every-label-module-accepts).
Switching layouts is done with commands, as above.

## Format fields

niri reports each layout by its full description (`English (US, intl., with dead
keys)`). niri-bar looks that up in the xkb registry
(`/usr/share/X11/xkb/rules/evdev.xml` and `evdev.extras.xml`, or under
`$XKB_CONFIG_ROOT`) to find the short forms, as libxkbregistry does for Waybar.

| Field | Example | Value |
|---|---|---|
| `{long}`, `{}` | `English (US, intl., with dead keys)` | The full description. |
| `{short}` | `us` | The layout's name. |
| `{shortDescription}` | `en` | Its short description. |
| `{variant}` | `intl` | The variant, empty for the base layout. |

If the registry cannot be read, a warning says so and only `{long}` has a value.
The result is trimmed, so a format of `" {short} "` does not leave stray spaces.

## CSS

`label#language`.
