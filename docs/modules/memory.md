---
title: memory
parent: Modules
nav_order: 8
---

# memory

RAM and swap from `/proc/meminfo`.

```jsonc
"memory": {
    "interval": 5,
    "format": " {used:0.1f}G",
    "states": { "warning": 70, "critical": 90 }
}
```

## Keys

| Key | Default | Meaning |
|---|---|---|
| `interval` | `30` | Seconds between reads. |
| `unit` | `"GiB"` | The unit of the size fields: `B`, `kB`, `kiB`, `MB`, `MiB`, `GB`, `GiB`, `TB`, `TiB`. |
| `states` | none | Named thresholds on the percentage used. |

Plus the [label keys]({{ site.baseurl }}{% link configuration.md %}#keys-every-label-module-accepts).

## Format fields

| Field | Value |
|---|---|
| `{percentage}`, `{}` | RAM in use, 0-100 (total minus available). |
| `{used}`, `{avail}`, `{total}` | RAM in `unit`, to two decimals; use `{used:.1f}` for one. |
| `{swapPercentage}` | Swap in use, 0-100. |
| `{swapUsed}`, `{swapAvail}`, `{swapTotal}` | Swap in `unit`. |
| `{swapState}` | `On` or `Off`. |
| `{icon}` | From `format-icons`, by percentage. |

The default format is `{}%`. The default tooltip is `{used:.1f}GiB used` (with your `unit`).

"Used" is `MemTotal - MemAvailable`, the memory programs actually hold, not counting
caches the kernel can reclaim.

## CSS

`label#memory`, plus the state class.
