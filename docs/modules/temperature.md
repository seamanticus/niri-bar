---
title: temperature
parent: Modules
nav_order: 9
---

# temperature

One sensor's temperature, from hwmon or a thermal zone.

```jsonc
"temperature": {
    "interval": 5,
    "hwmon-path-abs": "/sys/devices/pci0000:00/0000:00:18.3/hwmon",
    "input-filename": "temp1_input",
    "critical-threshold": 90,
    "format": "{temperatureC}°C"
}
```

## Choosing the sensor

`/sys/class/hwmon/hwmonN` numbers change between boots, so a fixed `hwmon-path` can
point at the wrong chip after a reboot. The stable ways to pick a sensor are, in the
order niri-bar tries them:

| Keys | Picks |
|---|---|
| `hwmon-by-name` + `input-filename` | the first hwmon whose `name` contains this text, e.g. `"k10temp"` or `"coretemp"` |
| `hwmon-path` | the first path in the list that exists (a string or a list) |
| `hwmon-path-abs` + `input-filename` | the first `hwmon*` directory inside this device path (a string or a list) |
| `hwmon-name` + `input-filename` | the hwmon whose `name` is exactly this |
| `thermal-zone` | `/sys/class/thermal/thermal_zone<N>/temp`; the default, with zone 0 |

To find yours:

```sh
grep . /sys/class/hwmon/*/name
```

A warning at startup says if no sensor matches.

## Keys

| Key | Default | Meaning |
|---|---|---|
| `interval` | `10` | Seconds between reads. |
| `critical-threshold` | none | At or above this (°C), the module gets `.critical` and uses `format-critical`. |
| `warning-threshold` | none | At or above this, `.warning` and `format-warning`. |
| the sensor keys above | | |

Plus the [label keys]({{ site.baseurl }}{% link configuration.md %}#keys-every-label-module-accepts).

## Format fields

| Field | Value |
|---|---|
| `{temperatureC}`, `{}` | Degrees Celsius, rounded. |
| `{temperatureF}` | Degrees Fahrenheit. |
| `{temperatureK}` | Kelvin. |
| `{icon}` | From `format-icons`, by temperature; a list spans 0 to `critical-threshold` (or 100). |

The default format and tooltip are `{temperatureC}°C`.

## CSS

`label#temperature`, with `.critical` or `.warning`:

```css
#temperature.critical { color: #ff5555; font-weight: 900; }
```
