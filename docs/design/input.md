---
title: Input and tooltips
parent: Design
nav_order: 4
---

# Input and tooltips

<div class="niri-bar-diagram" markdown="0">
{% include diagrams/input.svg %}
</div>

niri sends pointer events for the bar's surface; `wl::Client` keeps where the pointer is
and queues the presses and scrolls. Two paths follow.

**Hover.** After every input, and after every redraw (the layout may have moved under a
resting pointer), niri-bar finds the module under the pointer in the tree it last
drew. A new module restarts the 500 ms delay; the same module keeps its tooltip. When
the delay expires the tooltip's text is built, sized (and capped to the output), and
shown as an `xdg_popup` anchored under the module, which niri slides or flips to keep
on screen. If the stylesheet uses `:hover`, the hovered widget is marked and the bar
redrawn.

**Press and scroll.** A button or scroll on a module asks the module what to do:

| Outcome | For |
|---|---|
| launch | any `on-click*` or `on-scroll-*` command, as `sh -c` in its own process group |
| niri act | a workspace button: `FocusWorkspace`, on a fresh non-blocking socket |
| clock action | the clock's `actions`: switch the calendar's mode or month |
| volume | pulseaudio without scroll commands: set the sink volume by `scroll-step` |
| rerun | a `custom/*` module whose command just ran: run its `exec` again |

A press also closes the open tooltip, as GTK does.
