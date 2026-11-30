---
title: cpu
parent: Modules
nav_order: 7
---

# cpu

Processor usage from `/proc/stat`, with load averages and frequencies on request.

```jsonc
"cpu": {
    "interval": 5,
    "format": " {usage:>2}%",
    "states": { "busy": 80 }
}
```

## Keys

| Key | Default | Meaning |
|---|---|---|
| `interval` | `10` | Seconds between samples. |
| `states` | none | Named thresholds on total usage, see [States]({{ site.baseurl }}{% link configuration.md %}#states). |

Plus the [label keys]({{ site.baseurl }}{% link configuration.md %}#keys-every-label-module-accepts).

## Format fields

| Field | Value |
|---|---|
| `{usage}`, `{}` | Total usage since the last sample, 0-100. |
| `{usage<N>}` | Core N's usage, e.g. `{usage0}`. |
| `{icon}` | From `format-icons`, by total usage. |
| `{icon<N>}` | From `format-icons`, by core N's usage. |
| `{icons}` | One icon per core, side by side. |
| `{load}`, `{load1}`, `{load5}`, `{load15}` | Load averages, as `/proc/loadavg` prints them. |
| `{avg_frequency}`, `{min_frequency}`, `{max_frequency}` | Core frequencies in GHz, two decimals. |

The default format is `{usage}%`. The default tooltip is Waybar's: `Total: N%` and then
one `CoreN: M%` line per core.

The first value appears one second after start, once there are two samples to compare.

## What it reads

`/proc/stat` every interval. **`/proc/loadavg` and `/proc/cpuinfo` only if a format
uses `{load*}` or `{*_frequency}`**. `/proc/cpuinfo` is expensive to read: the kernel
prints several kilobytes per core each time, and on a 32-thread machine that was most
of niri-bar's own CPU time at a 1-second interval. Waybar reads all three every time.

Idle time includes iowait, and cores that are offline count as idle, both as Waybar
computes them.

## CSS

`label#cpu`, plus the state class.
