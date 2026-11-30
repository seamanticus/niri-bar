---
title: custom/*
parent: Modules
nav_order: 12
---

# custom/*

The output of a script. This is how niri-bar covers everything it does not do
itself: weather, updates, a crypto price, a VPN indicator. See [Scripts]({{ site.baseurl }}{% link scripts.md %})
for patterns and for writing scripts that are cheap to run.

```jsonc
"custom/updates": {
    "exec": "checkupdates | wc -l",
    "interval": 3600,
    "signal": 1,
    "format": " {}",
    "on-click": "foot -e sudo pacman -Syu; pkill -SIGRTMIN+1 niri-bar"
}
```

## Two modes

| | Interval | Continuous |
|---|---|---|
| Config | `"interval": N` | no `interval` |
| Runs | every N seconds, and on its signal | once, at start; restarted on its signal |
| Output | everything it prints before it exits | each line, as it prints it |
| Suited to | a command that answers and exits | a script that waits for events and prints on change |

A continuous script costs nothing while it waits: niri-bar sleeps in `poll()` until
the script writes a line. An interval script is a fork and exec each time.

**A run still going two intervals after it started is stopped and started again**,
so a command that hangs (a network call with no timeout) cannot freeze the module.

## Keys

| Key | Default | Meaning |
|---|---|---|
| `exec` | required | The command, run as `sh -c COMMAND`. `$HOME` and other variables expand as in any shell. |
| `interval` | none | Seconds between runs; unset makes the script continuous. |
| `signal` | none | 1-30. `pkill -SIGRTMIN+N niri-bar` runs it now (interval mode) or restarts it (continuous). |
| `return-type` | `"plain"` | `"plain"` or `"json"`, see below. |
| `exec-on-event` | `true` | After an `on-click*` or `on-scroll-*` command runs, run `exec` again. |
| `format` | `"{}"` | The text. |

Plus the [label keys]({{ site.baseurl }}{% link configuration.md %}#keys-every-label-module-accepts).
`exec-if`, `restart-interval` and `hide-empty-text` are not read.

## Output

**Plain:** line 1 is the text, line 2 (if any) the tooltip, line 3 (if any) a CSS class.

**JSON:** one object per line; in interval mode the last valid line wins.

```json
{"text": "21°", "tooltip": "Light rain", "class": "rain", "alt": "rain", "percentage": 40}
```

| Key | Use |
|---|---|
| `text` | the text, `{}` and `{text}` in `format` |
| `tooltip` | the tooltip |
| `class` | a CSS class, or a list of them |
| `alt` | `{alt}`, and the key for an object `format-icons` |
| `percentage` | `{percentage}`, and the index for a list `format-icons` |

A line that is not a JSON object is ignored, so a script's stray debug output does
not blank the module. A line longer than 64 KiB is dropped.

**Empty text hides the module.** So does a run that exits non-zero, as in Waybar.

## Format fields

| Field | Value |
|---|---|
| `{}`, `{text}` | The text. |
| `{icon}` | From `format-icons`, by `alt` or `percentage`. |
| `{alt}` | The `alt` value. |
| `{percentage}` | The `percentage` value. |

The text is markup: a script may print `<span color='#f00'>!</span>`. If its markup
does not parse, the text is shown with the tags removed, rather than not at all.

`tooltip-format` may use the same fields plus `{tooltip}`. Without it, the tooltip is
the script's `tooltip` (or line 2), else the formatted text.

## Processes

Each run is its own process group, with standard input on `/dev/null` and standard
output piped to niri-bar. Standard error is inherited, so a script's errors land next
to niri-bar's. Stopping a module (on restart, on a hang, or when niri-bar exits)
signals the whole group, so a script's own children stop with it.

## CSS

`label#custom-<name>`, plus every class the script gave. For
`custom/crypto`, that is `#custom-crypto`.
