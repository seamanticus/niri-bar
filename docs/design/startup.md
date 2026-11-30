---
title: Startup
parent: Design
nav_order: 1
---

# Startup

<div class="niri-bar-diagram" markdown="0">
{% include diagrams/startup.svg %}
</div>

Everything the bar needs is prepared once, before the first frame.

- **Config.** The file is parsed as JSONC, split into bar settings and module sections,
  and each section is read into its module's config struct by C++26 reflection: the
  member `format_wifi` *is* the key `format-wifi`, so the two cannot drift apart.
  `modules::build` then checks every format against the fields its module fills in,
  so a typo such as `{capacty}` stops the bar with its line and column.
- **Style.** The stylesheet is parsed into rules with their specificity. niri-bar's own
  defaults (a readable tooltip) are placed under it, so every rule you write wins a tie.
- **Fonts.** The font directories are scanned for TrueType files and their family,
  weight and italic names. Nothing is opened yet: a face is mapped into memory the
  first time a label asks for it.
- **System.** Signals are blocked and read through a signalfd, three timerfds are
  created, and the sockets to niri, the compositor and each module's source are
  opened. Interval scripts run for the first time and continuous ones start.

Then the [event loop]({{ site.baseurl }}{% link design/event-loop.md %}) begins.
