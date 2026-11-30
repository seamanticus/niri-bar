---
title: Modules and sources
parent: Design
nav_order: 5
---

# Modules and their sources

<div class="niri-bar-diagram" markdown="0">
{% include diagrams/sources.svg %}
</div>

Each module reads its data from the place that owns it, without a daemon in between:
niri's own IPC, the kernel's files and sockets, the PulseAudio server, or your script.
The protocol clients in the middle column (`niri::State`, `net::Client`,
`pulse::Client`, `modules::Script`) take bytes in and give state and requests out, and do
no I/O themselves, which is what lets the test suite feed them recorded bytes at compile
time.

**Pushed** sources (niri, PulseAudio, netlink, uevents, continuous scripts) cost nothing
until something changes. **Interval** sources (`/proc`, hwmon, interval scripts) are read
on their module's `interval`, on the boot clock. The details of each are on the
[module pages]({{ site.baseurl }}{% link modules/index.md %}).
