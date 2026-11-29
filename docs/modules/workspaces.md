---
title: niri/workspaces
parent: Modules
nav_order: 1
---

# niri/workspaces

One button per niri workspace, kept current from niri's event stream (no polling).

```jsonc
"niri/workspaces": {
    "format": "{icon}",
    "format-icons": { "focused": "", "urgent": "", "default": "" },
    "on-click": "activate"
}
```

## Keys

| Key | Default | Meaning |
|---|---|---|
| `format` | `"{value}"` | Each button's text. |
| `format-icons` | none | What `{icon}` shows: an object, see below. |
| `all-outputs` | `false` | Show every output's workspaces on every bar. By default each bar shows its own output's. |
| `on-click` | `"activate"` | `"activate"` is the only accepted value; clicking any mouse button focuses the workspace. |
| `disable-click` | `false` | Clicks do nothing. |

## Format fields

| Field | Value |
|---|---|
| `{value}`, `{}` | The workspace's name if it has one, else its index. |
| `{name}` | The workspace's name, empty if unnamed. |
| `{index}` | Its index on its output (1-based, as niri numbers them). |
| `{output}` | Its output's connector name, e.g. `eDP-1`. |
| `{icon}` | The first `format-icons` entry that applies, in this order: `urgent`, `active`, `focused`, `empty`, the workspace's name, its index, `default`. Without a matching entry, the value. |

Names are escaped, so a workspace named `<dev>` shows as written.

## CSS

The module is `box#workspaces`; each workspace is a `button` holding a `label`.

| Selector | Matches |
|---|---|
| `#workspaces button` | every button |
| `#workspaces button.focused` | the focused workspace (one in the whole session) |
| `#workspaces button.active` | the workspace shown on its output (one per output) |
| `#workspaces button.urgent` | a workspace with an urgent window |
| `#workspaces button.empty` | a workspace with no windows |
| `#workspaces button.current_output` | a workspace on this bar's output (with `all-outputs`) |
| `#workspaces button#niri-workspace-<value>` | one workspace by name or index |
| `#workspaces button:hover` | the button under the pointer |

## Differences from Waybar

- Buttons are always in niri's order: by output, then index.
- `persistent-workspaces`, `sort-by-*` and `current-only` are not read.
