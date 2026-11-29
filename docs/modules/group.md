---
title: group/*
parent: Modules
nav_order: 13
---

# group/*

A box around other modules, so they can share a background, a border or a margin.

```jsonc
"modules-right": ["group/hardware", "clock"],
"group/hardware": {
    "orientation": "inherit",
    "modules": ["cpu", "memory", "temperature"]
}
```

```css
#hardware {
    border-radius: 8px;
    background-color: #363636;
    padding: 0px 4px;
}
```

## Keys

| Key | Default | Meaning |
|---|---|---|
| `modules` | `[]` | The modules inside, in order. They may be groups too, up to two levels deep. |
| `orientation` | - | Accepted for compatibility. Groups are always horizontal. |

A group has no text, tooltip or click actions of its own; the modules inside keep theirs.

## CSS

`box#<name>`: `group/hardware` is `#hardware`. The modules inside are its children, so
`#hardware #cpu` and `#hardware > label` select them.

## Differences from Waybar

`drawer` (a group that expands on hover) is not supported, as niri-bar has no animations.
