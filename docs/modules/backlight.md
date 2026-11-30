---
title: backlight
parent: Modules
nav_order: 6
---

# backlight

Screen brightness, read from `/sys/class/backlight`.

```jsonc
"backlight": {
    "format": "{icon} {percent}",
    "format-icons": ["", "", ""],
    "on-scroll-up":   "brightnessctl s 5%+",
    "on-scroll-down": "brightnessctl s 5%-"
}
```

## Updates

The kernel sends a uevent on every brightness change, from keys, `brightnessctl` or
anything else, and niri-bar rereads at once. There is no polling by default.

## Keys

| Key | Default | Meaning |
|---|---|---|
| `device` | the largest `max_brightness` | The device under `/sys/class/backlight`, e.g. `amdgpu_bl1`, `intel_backlight`. |
| `interval` | none | Also reread every this many seconds. Only needed if a driver does not send uevents. |
| `states` | none | Named thresholds, see [States]({{ site.baseurl }}{% link configuration.md %}#states). |

Plus the [label keys]({{ site.baseurl }}{% link configuration.md %}#keys-every-label-module-accepts).
niri-bar does not change brightness itself; use `on-scroll-*` with `brightnessctl` or
`light`, as in Waybar.

## Format fields

| Field | Value |
|---|---|
| `{percent}`, `{}` | Brightness, 0-100, rounded. |
| `{icon}` | From `format-icons`, by percent. |

The default tooltip shows the label's format again, unless `tooltip-format` is set.

## Devices

For `amdgpu_bl*` and `apple-panel-bl`, niri-bar reads `brightness`, because those
drivers' `actual_brightness` lags behind. For every other device it reads
`actual_brightness`, as Waybar does.

## CSS

`label#backlight`, plus the state class.
