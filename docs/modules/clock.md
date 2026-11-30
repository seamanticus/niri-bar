---
title: clock
parent: Modules
nav_order: 4
---

# clock

The time, in `strftime` syntax, with an optional calendar in its tooltip.

```jsonc
"clock": {
    "format": "{:%b-%d %a %H:%M}",
    "tooltip-format": "<span size='11pt'>{calendar}</span>",
    "calendar": {
        "mode": "month",
        "weeks-pos": "right",
        "on-scroll": 1,
        "format": {
            "months":   "<span color='#2299ff'><b>{}</b></span>",
            "weekdays": "<span color='#ffcc66'><b>{}</b></span>",
            "weeks":    "<span color='#99ffdd'><b>W{}</b></span>",
            "today":    "<span color='#ffff00'><b><u>{}</u></b></span>"
        }
    },
    "actions": {
        "on-click-right": "mode",
        "on-scroll-up":   "shift_up",
        "on-scroll-down": "shift_down"
    }
}
```

## Keys

| Key | Default | Meaning |
|---|---|---|
| `format` | `"{:%H:%M}"` | The text: any number of `{:<strftime>}` fields with literal text between. |
| `tooltip-format` | none | The tooltip. `{calendar}` is the calendar; `{:%...}` fields work too. Without it, there is no tooltip. |
| `calendar` | see below | How `{calendar}` looks. |
| `actions` | none | What clicks and scrolls do to the calendar. |

Plus the [label keys]({{ site.baseurl }}{% link configuration.md %}#keys-every-label-module-accepts).
A click or scroll with a calendar action opens the tooltip if it is closed.

## Ticking

The clock redraws when its text can change: **once a minute**, on the minute,
unless the format shows seconds (`%S`, `%T`, `%r`, `%s`, `%c`, `%X`, `%+`), in which
case once a second. Its timer is on the wall clock and is cancelled by any clock
change, so it follows NTP corrections, manual `date` changes and resume immediately.
A timezone change (`timedatectl set-timezone`) shows on the next tick, without a
restart.

Day and month names follow `LC_TIME` (or `LC_ALL`, `LANG`).

## Calendar

| Key | Default | Meaning |
|---|---|---|
| `mode` | `"month"` | `"month"`: one month. `"year"`: the whole year. |
| `mode-mon-col` | `3` in year mode, `1` otherwise | Months per row: 1, 2, 3, 4, 6 or 12. |
| `weeks-pos` | hidden | `"left"` or `"right"`: show week numbers on that side. |
| `on-scroll` | `1` | Months per `shift_up` / `shift_down` (multiplied by 12 in year mode). |
| `first-day-of-week` | `1` (Monday) | 0 (Sunday) to 6 (Saturday). |
| `iso8601` | `false` | Monday first, ISO 8601 week numbers. |
| `weeks-numbering` | from the first day | `"iso"`, `"monday"` (`%W`) or `"sunday"` (`%U`). |
| `format.months` | `"{}"` | Each month's heading. |
| `format.weekdays` | `"{}"` | The weekday row. |
| `format.days` | `"{}"` | Each day. |
| `format.today` | `"{}"` | Today. |
| `format.weeks` | `""` | Each week number; needs `weeks-pos`. |

Each `format.*` is markup with `{}` standing for the text. The layout (widths,
padding, where week numbers go) matches Waybar's character for character, so a
monospace font keeps it aligned.

{: .note }
Waybar takes the first weekday from the locale. niri-bar defaults to Monday, the
first day in most locales; set `first-day-of-week: 0` for Sunday.

## Actions

`actions` maps an input to an action:

| Action | Effect |
|---|---|
| `mode` | Switch between month and year view. |
| `shift_up`, `shift_down` | Move the calendar forward or back by `on-scroll` months (or years). |
| `shift_reset` | Back to the current month. |

The inputs are the same names as the commands: `on-click`, `on-click-right`,
`on-click-middle`, `on-scroll-up`, `on-scroll-down` and the rest. `calendar.on-click-right`
is read as an older spelling of `actions.on-click-right`.

`tz_up` and `tz_down` are a warning: niri-bar shows the local time only.

## CSS

`label#clock`. The calendar is drawn in the tooltip, styled by `tooltip` and `tooltip label`.
