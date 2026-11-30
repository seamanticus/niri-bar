---
title: niri/window
parent: Modules
nav_order: 2
---

# niri/window

The focused window's title, kept current from niri's event stream.

```jsonc
"niri/window": {
    "format": "{app_id}: {title}",
    "max-length": 60,
    "separate-outputs": true
}
```

## Keys

| Key | Default | Meaning |
|---|---|---|
| `format` | `"{title}"` | The text. |
| `separate-outputs` | `false` | Each bar shows the window focused on *its* output's active workspace. By default every bar shows the one window with keyboard focus. |
| `show-empty` | `false` | Keep the module (with empty fields) when the workspace has no window. By default it hides. |
| `icon`, `icon-size` | - | Accepted for compatibility; app icons are not drawn. |
| `rewrite` | - | Not supported: a non-empty object is a warning, and titles are shown as they are. |

Plus the [label keys]({{ site.baseurl }}{% link configuration.md %}#keys-every-label-module-accepts).
`max-length` is the usual way to keep long titles in check.

## Format fields

| Field | Value |
|---|---|
| `{title}`, `{}` | The window's title. |
| `{app_id}` | Its Wayland app id, e.g. `firefox`, `foot`. |
| `{col}` | Its column in niri's scrolling layout (1-based). |
| `{max_col}` | The number of columns on its workspace. |

Titles and app ids are escaped: a title containing `<` or `&` shows as written, and
cannot inject markup.

## CSS

The module is `label#window`. It also sets classes on the **bar's window**, as Waybar
does, so the whole bar can react:

| Selector | Matches |
|---|---|
| `window#niri-bar.empty` | the workspace has no window |
| `window#niri-bar.solo` | the window is alone on its workspace |

```css
window#niri-bar.empty { background-color: transparent; }
```
