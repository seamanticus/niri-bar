---
title: battery
parent: Modules
nav_order: 5
---

# battery

Charge, status and time left, read from `/sys/class/power_supply`.

```jsonc
"battery": {
    "format": "{icon} {capacity}%",
    "format-charging": "󰂄 {capacity}%",
    "format-plugged": " {capacity}%",
    "format-icons": ["󰁺", "󰁼", "󰁾", "󰂀", "󰁹"],
    "states": { "warning": 35, "critical": 15 },
    "events": {
        "on-discharging-warning":  "notify-send 'Low battery'",
        "on-discharging-critical": "notify-send -u critical 'Very low battery'"
    },
    "tooltip-format": "{timeTo}\nPower: {power} W\nHealth: {health}%\nCycles: {cycles}"
}
```

## Updates

The kernel announces every plug, unplug and status change with a **uevent**, and
niri-bar rereads the battery the moment one arrives. `interval` only refreshes the
charge between events; 30 to 60 seconds is plenty.

{: .note }
Reading a battery is not free: on many laptops the kernel asks the firmware (ACPI)
for each file, which shows up as a few milliseconds of kernel time per read.
A short `interval` costs more than it looks.

## Keys

| Key | Default | Meaning |
|---|---|---|
| `bat` | first battery by name | The `power_supply` name to show, e.g. `BAT1`. |
| `adapter` | first `Mains` or `USB` supply | The charger to read for `Plugged`. |
| `interval` | `60` | Seconds between rereads. |
| `design-capacity` | `false` | Show the charge against the design capacity rather than the current full capacity. |
| `full-at` | none | Treat this charge (1-99) as full and scale to it, for batteries limited by a charge threshold. |
| `full-at-plugged` | `false` | Show `Plugged` rather than `Full` while on mains. |
| `states` | none | Named thresholds, the lowest matching one wins, see [States]({{ site.baseurl }}{% link configuration.md %}#states). |
| `events` | none | Commands run on changes, see below. |
| `format-time` | `"{H} h {M} min"` | How `{time}` and `{timeTo}` write a duration: `{H}` hours, `{M}` minutes of the hour, `{m}` the same, zero-padded to two digits. Empty under a minute. |
| `format-eta` | `"{:%H:%M}"` | How `{eta}` writes the clock time it empties or fills. |
| `format-<status>`, `format-<state>`, `format-<status>-<state>` | - | Chosen in that order, most specific first. |

Plus the [label keys]({{ site.baseurl }}{% link configuration.md %}#keys-every-label-module-accepts).

## Format fields

| Field | Value |
|---|---|
| `{capacity}`, `{}` | The charge, 0-100. |
| `{icon}` | From `format-icons`, by charge; an object is keyed by `<status>-<state>`, `<status>`, `<state>`, then `default`. |
| `{power}` | Power draw in watts, e.g. `9.874`. Use `{power:.1f}` to round. |
| `{time}` | Time to empty (discharging) or full (charging), in `format-time`; empty if unknown. |
| `{timeTo}` | `Empty in 3 h 12 min`, `Full in 45 min`, or the status. |
| `{eta}` | The clock time it empties or fills, in `format-eta`; empty under a minute. |
| `{health}` | Full capacity against design capacity, in percent, one decimal. |
| `{cycles}` | Charge cycles, as the driver counts them. |

The default `tooltip-format` is `{timeTo}`.

## Status

The status is the battery's own, corrected as Waybar does:

| Status | Class | When |
|---|---|---|
| `Charging` | `.charging` | charging |
| `Discharging` | `.discharging` | on battery |
| `Full` | `.full` | full, or at 100 % while the driver still says charging |
| `Plugged` | `.plugged` | on mains but not charging (a charge threshold, or a full battery with `full-at-plugged`) |
| `Not charging` | `.not-charging` | the driver's own idle state |
| `Unknown` | `.unknown` | the driver does not say |

The status selects `format-<status>` using the class's spelling
(`format-not-charging`).

## Events

`events` runs a command once when the battery enters a state:

| Key | Runs when |
|---|---|
| `on-discharging-<state>` | discharging, and the state becomes `<state>` |
| `on-charging-<state>` | charging (or plugged), and the state becomes `<state>` |
| `on-discharging-<capacity>` | discharging at exactly that charge, with no state |
| `on-discharging`, `on-charging` | the direction changes |

Each fires once per change, not on every reread.

## CSS

`label#battery`, with the status class and the state class:

```css
#battery.critical:not(.charging) { background-color: #aa0000; }
```

The state is also set on the bar's window as `battery-<state>`, so a critical battery
can recolour the whole bar: `window#niri-bar.battery-critical`.

## Differences from Waybar

- Waybar sums every battery it finds. niri-bar shows one: `bat`, or the first by
  name. Two batteries are rare, and adding them makes the time estimate wrong when
  they discharge one after the other.
- `bat-compatibility`, `weighted-average` and `format-alt` are not read.
