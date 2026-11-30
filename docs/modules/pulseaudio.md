---
title: pulseaudio
parent: Modules
nav_order: 11
---

# pulseaudio

Volume and mute of the default output (sink) and input (source), from the PulseAudio
server. **PipeWire's `pipewire-pulse` is a PulseAudio server**, so this works on both.

```jsonc
"pulseaudio": {
    "format": "{icon} {volume}%{format_source}",
    "format-muted": " {format_source}",
    "format-bluetooth": "{icon} {volume}%",
    "format-source": "  {volume}%",
    "format-source-muted": "",
    "format-icons": { "headphone": "", "default": ["", "", ""] },
    "scroll-step": 5,
    "max-volume": 150,
    "on-click": "pavucontrol"
}
```

## How it listens

niri-bar speaks the PulseAudio native protocol itself, on
`$XDG_RUNTIME_DIR/pulse/native` (or a `unix:` path in `$PULSE_SERVER`). It subscribes
to changes, so volume keys, `pactl`, `pavucontrol` and device switches show at once,
without polling. If the server restarts, the module hides and reconnects within
seconds.

The socket never blocks the bar: a server that stops reading counts as gone and is
reconnected.

## Keys

| Key | Default | Meaning |
|---|---|---|
| `scroll-step` | `1` | Percent per scroll step. Scrolling changes the volume unless `on-scroll-up` / `on-scroll-down` are set. |
| `max-volume` | `100` | The highest volume scrolling goes to, in percent (above 100 amplifies). |
| `format-source` | `"{volume}%"` | What `{format_source}` shows. |
| `format-source-muted` | `"{volume}%"` | What it shows while the input is muted. |
| `states` | none | Named thresholds on the volume; the lowest matching one wins. |
| `format-muted`, `format-bluetooth`, `format-bluetooth-muted`, `format-<state>`... | - | See below. |

Plus the [label keys]({{ site.baseurl }}{% link configuration.md %}#keys-every-label-module-accepts).

## Which format

`format[-bluetooth][-muted][-<state>]`, falling back as Waybar does: a muted Bluetooth
sink without `format-bluetooth-muted` uses `format-muted`, and so on down to `format`.

## Format fields

| Field | Value |
|---|---|
| `{volume}`, `{}` | The output's volume, 0-153 (or more). |
| `{icon}` | From `format-icons`, tried in this order: `<sink>-muted`, `<sink>`, `<source>`, `<port>-muted`, `<port>`, `default`. `<sink>` is the device name; `<port>` one of `headphone`, `speaker`, `hdmi`, `headset`, `hands-free`, `portable`, `car`, `hifi`, `phone`. |
| `{desc}` | The output's description, e.g. `Built-in Audio Analog Stereo`. |
| `{format_source}` | The input, formatted by `format-source` or `format-source-muted`. |
| `{source_volume}` | The input's volume. |
| `{source_desc}` | The input's description. |

In `format-source*`, `{volume}` and `{}` are the input's volume.

The default format is `{volume}%`. The default tooltip is the output's description.

## CSS

`label#pulseaudio`, with:

| Class | When |
|---|---|
| `.muted`, `.sink-muted` | the output is muted |
| `.source-muted` | the input is muted |
| `.bluetooth` | the output is a Bluetooth device |
| the state's name | a state applies |
