---
title: Tooltips
nav_order: 7
---

# Tooltips

Rest the pointer on a module for **half a second** (GTK's delay, which Waybar has) and
its tooltip opens below it, or above it on a bottom bar. The compositor keeps it on
screen, sliding it sideways at the screen's edge.

- Moving to another module closes the tooltip and starts the delay again.
- Moving between the buttons of one module (workspaces) keeps it open.
- Leaving the bar closes it.
- A click closes it, as in GTK. A click that changes the clock's calendar keeps it open.
- While it is open it updates in place: a CPU tooltip ticks with the module.

## Content

| Module | Default tooltip |
|---|---|
| clock | none; set `tooltip-format`, usually with `{calendar}` |
| battery | `{timeTo}`: `Empty in 3 h 12 min` |
| backlight, network, temperature | the label's own format |
| cpu | `Total: N%`, then `CoreN: M%` per core |
| memory | `{used:.1f}GiB used` |
| pulseaudio | the output device's description |
| custom | the script's `tooltip`, else its text |
| niri/window | the full window title (useful with `max-length`) |
| niri/workspaces, niri/language, groups | none |

`tooltip-format` overrides the default; `tooltip-format-<state>` applies while a state
does. `"tooltip": false` turns a module's tooltip off.

Tooltips may span several lines (`\n` in the format) and are markup, so the calendar
can colour today.

## Style

The tooltip is `tooltip` holding a `label`:

```css
tooltip {
    background-image: linear-gradient(rgba(20, 20, 20, 1), rgba(50, 50, 50, 1));
    border: 2px solid #666666;
    border-radius: 8px;
}
tooltip label {
    color: #cccccc;
    font-family: 'JetBrainsMono Nerd Font Propo';
    padding: 4px;
}
```

niri-bar starts from a readable default (`rgba(30, 30, 30, 0.9)` background, white text,
4px radius, 6px padding) and lays your rules over it. The tooltip is matched as its own
tree, `tooltip > label`: rules that name other elements or ids do not reach it, while
`*`, `tooltip` and `label` rules do.

A tooltip is never wider or taller than its bar's output is wide, whatever a script
prints.
