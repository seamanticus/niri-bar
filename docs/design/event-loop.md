---
title: Event loop
parent: Design
nav_order: 2
---

# The event loop

<div class="niri-bar-diagram" markdown="0">
{% include diagrams/event-loop.svg %}
</div>

The whole bar is one loop on one thread, read from the top left:

1. **`poll()`** waits on every file descriptor at once, with no timeout. While nothing
   happens the process is asleep and uses no CPU.
2. **Each ready descriptor** is handed to its handler, the rows of the table. Handlers
   only update state: a protocol client consumes the bytes, a module rereads its file,
   a script's output is parsed. Anything that changes what a bar shows marks it stale.
3. **Stale bars are redrawn**, but only those whose styled widget tree actually differs
   from the one on screen (see [Rendering]({{ site.baseurl }}{% link design/rendering.md %})).
4. **Requests are flushed** to the compositor in one `sendmsg`, with any shared-memory
   file descriptors attached.
5. **Timers are armed** for the next deadline: the clock's tick on the wall clock, and
   the earliest module interval on the boot clock. Then back to `poll()`.

Three timers, three clocks:

| Timer | Clock | Why this clock |
|---|---|---|
| clock tick | `CLOCK_REALTIME` | The clock shows wall time. The kernel cancels the timer whenever the time is set, so a clock change shows at once. |
| intervals | `CLOCK_BOOTTIME` | Never jumps backwards, so a clock set back cannot stall modules; counts suspend, so modules refresh as soon as the machine wakes. |
| tooltip delay | `CLOCK_MONOTONIC` | A plain 500 ms delay. |

Every socket to another process is non-blocking. A peer that stops reading counts as
gone and is reconnected, so no source can freeze the bar.
