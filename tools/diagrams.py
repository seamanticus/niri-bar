#!/usr/bin/env python3
"""Draws the architecture diagrams in docs/design/ as SVG, into docs/_includes/diagrams/.

    tools/diagrams.py

JetBrains Mono advances every glyph by 0.6 em, so text widths are exact: the script checks
that every line fits its block, that no two blocks overlap and that no arrow crosses a block,
and refuses to write anything otherwise.
"""

import html
import pathlib
import sys

OUT = pathlib.Path(__file__).resolve().parent.parent / "docs" / "_includes" / "diagrams"

FONT = "'JetBrains Mono','JetBrainsMono Nerd Font Mono','JetBrainsMono Nerd Font',ui-monospace,monospace"
TITLE_PX, BODY_PX, LINE = 13, 11.5, 16
PAD = 14

INK = "#c9d1df"      # body text
DIM = "#7d889c"      # labels, arrows
BRIGHT = "#e6edf3"   # diagram title
BLOCK = "#151a24"    # inside every block
CANVAS = "#0b0f15"

ACCENTS = {
    "teal": "#5fd4c4",    # sources: what the bar reads
    "violet": "#a99cf0",  # the event loop
    "amber": "#f2c46d",   # state and decisions
    "blue": "#79b8ff",    # rendering
    "green": "#8fd694",   # output to the compositor
    "rose": "#f2899c",    # triggers and control
    "dim": DIM,
}


class Box:
    def __init__(self, x, y, w, h):
        self.x, self.y, self.w, self.h = x, y, w, h

    def left(self, dy=None):
        return (self.x, self.y + (self.h / 2 if dy is None else dy))

    def right(self, dy=None):
        return (self.x + self.w, self.y + (self.h / 2 if dy is None else dy))

    def top(self, dx=None):
        return (self.x + (self.w / 2 if dx is None else dx), self.y)

    def bottom(self, dx=None):
        return (self.x + (self.w / 2 if dx is None else dx), self.y + self.h)

    @property
    def cx(self):
        return self.x + self.w / 2

    @property
    def cy(self):
        return self.y + self.h / 2


def box_height(lines):
    return 40 if not lines else 46 + LINE * len(lines)


class Diagram:
    def __init__(self, name, w, h, title, subtitle):
        self.name, self.w, self.h = name, w, h
        self.back, self.front, self.boxes, self.segments, self.errors = [], [], [], [], []
        self.markers = set()
        self.front.append(self.text(40, 44, title, 19, BRIGHT, weight=600))
        self.front.append(self.text(40, 66, subtitle, 12, DIM))

    @staticmethod
    def text(x, y, s, px, fill, weight=400, anchor="start", spacing=0):
        extra = f' letter-spacing="{spacing}"' if spacing else ""
        return (f'<text x="{x:g}" y="{y:g}" font-size="{px}" font-weight="{weight}" fill="{fill}" '
                f'text-anchor="{anchor}"{extra}>{html.escape(s)}</text>')

    def fits(self, s, px, room, where):
        need = len(s) * 0.6 * px
        if need > room + 0.01:
            self.errors.append(f"{self.name}: '{s}' needs {need:.0f}px, {where} has {room:.0f}px")

    def group(self, x, y, w, h, label, accent):
        c = ACCENTS[accent]
        self.back.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="14" fill="{c}" fill-opacity="0.045" '
                         f'stroke="{c}" stroke-opacity="0.28" stroke-dasharray="4 5"/>')
        self.back.append(self.text(x + 16, y + 22, label.upper(), 10.5, c, 600, spacing=1.6))
        self.fits(label, 10.5 + 1.6 / 0.6, w - 32, "group " + label)

    def box(self, x, y, w, title, lines=(), accent="blue", h=None):
        h = h or box_height(lines)
        c = ACCENTS[accent]
        self.front.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="10" fill="{BLOCK}" fill-opacity="0.94" '
                          f'stroke="{c}" stroke-opacity="0.55" stroke-width="1.2"/>')
        if lines:
            self.front.append(self.text(x + PAD, y + 26, title, TITLE_PX, c, 600))
            for i, line in enumerate(lines):
                self.front.append(self.text(x + PAD, y + 46 + LINE * i, line, BODY_PX, INK))
                self.fits(line, BODY_PX, w - 2 * PAD, f"block '{title}'")
        else:
            self.front.append(self.text(x + w / 2, y + h / 2 + 4.5, title, TITLE_PX, c, 600, anchor="middle"))
        self.fits(title, TITLE_PX, w - 2 * PAD, f"block '{title}'")
        b = Box(x, y, w, h)
        self.boxes.append(b)
        return b

    def chain(self, x, y, w, specs, gap=26, accent="blue"):
        """Blocks stacked downwards, each joined to the next by an arrow."""
        out = []
        for spec in specs:
            title, lines = spec[0], spec[1]
            b = self.box(x, y, w, title, lines, spec[2] if len(spec) > 2 else accent)
            if out:
                self.arrow([out[-1].bottom(), b.top()])
            out.append(b)
            y += b.h + gap
        return out

    def arrow(self, points, accent="dim", label=None, at=None, dashed=False, head=True):
        c = ACCENTS[accent]
        self.markers.add(accent)
        d = "M" + " L".join(f"{x:g},{y:g}" for x, y in points)
        dash = ' stroke-dasharray="5 4"' if dashed else ""
        end = f' marker-end="url(#{self.name}-head-{accent})"' if head else ""
        self.back.append(f'<path d="{d}" fill="none" stroke="{c}" stroke-opacity="0.85" stroke-width="1.4" '
                         f'stroke-linejoin="round"{dash}{end}/>')
        self.segments += list(zip(points, points[1:]))
        if label:
            lx, ly = at
            w = len(label) * 0.6 * 10.5 + 12
            self.front.append(f'<rect x="{lx - w / 2:g}" y="{ly - 9:g}" width="{w:g}" height="17" rx="8" fill="{CANVAS}" '
                              f'fill-opacity="0.95" stroke="{c}" stroke-opacity="0.35"/>')
            self.front.append(self.text(lx, ly + 3.8, label, 10.5, c, anchor="middle"))

    def note(self, x, y, s, accent="dim", anchor="start"):
        self.front.append(self.text(x, y, s, 11, ACCENTS[accent], anchor=anchor))

    def check(self):
        for i, a in enumerate(self.boxes):
            if a.x < 0 or a.y < 0 or a.x + a.w > self.w or a.y + a.h > self.h:
                self.errors.append(f"{self.name}: block at {a.x},{a.y} leaves the canvas")
            for b in self.boxes[i + 1:]:
                if a.x < b.x + b.w and b.x < a.x + a.w and a.y < b.y + b.h and b.y < a.y + a.h:
                    self.errors.append(f"{self.name}: blocks at {a.x},{a.y} and {b.x},{b.y} overlap")
        for (x1, y1), (x2, y2) in self.segments:
            if x1 != x2 and y1 != y2:
                self.errors.append(f"{self.name}: diagonal segment {x1},{y1} -> {x2},{y2}")
                continue
            for b in self.boxes:
                # The block's interior, shrunk so that an arrow ending on its edge does not count.
                l, r, t, bt = b.x + 2, b.x + b.w - 2, b.y + 2, b.y + b.h - 2
                if y1 == y2 and t < y1 < bt and min(x1, x2) < r and max(x1, x2) > l:
                    self.errors.append(f"{self.name}: arrow at y={y1:g} crosses the block at {b.x},{b.y}")
                if x1 == x2 and l < x1 < r and min(y1, y2) < bt and max(y1, y2) > t:
                    self.errors.append(f"{self.name}: arrow at x={x1:g} crosses the block at {b.x},{b.y}")
        return self.errors

    def svg(self):
        defs = "".join(
            f'<marker id="{self.name}-head-{a}" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="9" markerHeight="9" '
            f'markerUnits="userSpaceOnUse" orient="auto"><path d="M0,1 L9,5 L0,9 z" fill="{ACCENTS[a]}"/></marker>'
            for a in sorted(self.markers))
        body = "\n".join(self.back + self.front)
        return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {self.w} {self.h}" width="100%" '
                f'style="max-width:{self.w}px;height:auto" font-family="{FONT}" role="img" aria-label="{html.escape(self.name)}">\n'
                f'<defs>{defs}</defs>\n'
                f'<rect x="0.5" y="0.5" width="{self.w - 1}" height="{self.h - 1}" rx="18" fill="{CANVAS}" fill-opacity="0.82" '
                f'stroke="#283040"/>\n{body}\n</svg>\n')


# 1. The whole bar in one picture.
def overview():
    d = Diagram("overview", 1190, 850, "niri-bar at a glance",
                "Read once at startup; then one thread sleeps in poll() and redraws only what changed.")
    d.group(324, 86, 622, 124, "Startup - read once", "amber")
    cfg = d.box(340, 116, 186, "config.jsonc", ["JSONC parser", "reflection -> structs"], "amber")
    css = d.box(542, 116, 186, "style.css", ["CSS subset parser", "-> Stylesheet"], "amber")
    fonts = d.box(744, 116, 186, "fonts", ["~/.local/share/fonts", "TrueType, mmap'd"], "amber")

    d.group(24, 240, 282, 574, "Sources", "teal")
    sources = [
        ("Wayland socket", ["niri as compositor:", "configure, release, pointer"]),
        ("niri IPC", ["EventStream: workspaces,", "windows, keyboard layouts"]),
        ("Kernel", ["/sys, /proc, uevents,", "rtnetlink, nl80211"]),
        ("PulseAudio server", ["sinks, sources, volume", "(pipewire-pulse too)"]),
        ("Scripts", ["custom/* stdout, one", "pipe per running script"]),
        ("Timers and signals", ["timerfd: wall, boot, hover", "signalfd: CHLD, RTMIN+N"]),
    ]
    src = [d.box(40, 270 + 90 * i, 250, t, l, "teal") for i, (t, l) in enumerate(sources)]
    for b in src:
        d.arrow([b.right(), (315, b.cy)], "teal", head=False)
    d.arrow([(315, src[0].cy), (315, src[-1].cy)], "teal", head=False)

    d.group(324, 240, 302, 574, "Event loop - one thread", "violet")
    poll = d.box(340, 270, 270, "poll()", ["sleeps until a file", "descriptor is ready:", "no busy loop, no threads"], "violet")
    d.arrow([(315, 317), poll.left(47)], "teal")
    clients = d.box(340, 394, 270, "protocol clients", ["bytes in, requests out", "wl::Client  niri::State",
                                                         "pulse::Client  net::Client", "modules::Script"], "violet")
    state = d.box(340, 534, 270, "module state", ["13 module kinds", "a change marks it stale"], "amber")
    arm = d.box(340, 642, 270, "next deadlines", ["earliest due time ->", "two timerfds, then poll"], "violet")
    d.arrow([poll.bottom(), clients.top()], "violet")
    d.arrow([clients.bottom(), state.top()], "violet")
    d.arrow([arm.left(), (330, arm.cy), (330, 345), (340, 345)], "violet")

    d.group(644, 240, 302, 574, "Rendering - when stale", "blue")
    r = d.chain(660, 270, 270, [
        ("styled tree", ["modules -> widgets", "CSS cascade, :hover", "skip if unchanged"]),
        ("layout and text", ["boxes left, center, right", "markup -> runs -> glyphs"]),
        ("software painter", ["premultiplied ARGB", "rounded borders, gradients"]),
        ("shm buffers", ["sealed memfd, 2 frames", "attach, damage, commit"]),
    ], gap=30)
    d.arrow([state.right(), (636, state.cy), (636, 317), r[0].left(47)], "amber")
    d.arrow([r[-1].left(46), (640, r[-1].y + 46), (640, arm.cy), arm.right()], "violet")

    d.arrow([(cfg.cx, cfg.y + cfg.h), (cfg.cx, 240)], "amber")
    d.arrow([css.bottom(), (css.cx, 225), (780, 225), (780, 240)], "amber")
    d.arrow([fonts.bottom(), (fonts.cx, 240)], "amber")

    d.group(964, 590, 202, 118, "Screen", "green")
    niri = d.box(980, 620, 170, "niri", ["a layer-shell bar", "on every output"], "green")
    d.arrow([(r[-1].x + r[-1].w, niri.cy), niri.left()], "green")
    return d


# 2. Startup, lane by lane.
def startup():
    d = Diagram("startup", 1140, 880, "Startup",
                "Four independent preparations, then the event loop. Any error stops here with file:line:column.")
    lanes = [
        ("Config", 40, [
            ("find the config", ["-c PATH, else config,", "else config.jsonc"]),
            ("json::parse", ["JSONC: comments, trailing", "commas, depth <= 16"]),
            ("config::load", ["bar settings vs module", "sections; unlisted warns"]),
            ("config::read<T>", ["reflection: format-wifi ->", "member format_wifi"]),
            ("modules::build", ["checks formats, states,", "intervals; bad field: error"]),
            ("Bar", ["13 module kinds in one", "std::variant"], "amber"),
        ]),
        ("Style", 310, [
            ("read style.css", ["or -s PATH"]),
            ("style::parse", ["selectors, specificity,", "@define-color, warnings"]),
            ("defaults under it", ["a readable tooltip;", "your rules win ties"]),
            ("Stylesheet", ["matched per widget", "at every redraw"], "amber"),
        ]),
        ("Fonts", 580, [
            ("font_dirs()", ["$XDG_DATA_HOME/fonts", "$XDG_DATA_DIRS/*/fonts"]),
            ("text::scan", ["every .ttf: family,", "weight, italic"]),
            ("text::Library", ["opens a face on first use:", "mmap, glyph cache"], "amber"),
        ]),
        ("System", 850, [
            ("signals", ["blocked, read by signalfd;", "SIGUSR1/2 ignored"]),
            ("timerfds", ["wall: the clock's tick", "boot: every interval", "monotonic: hover delay"]),
            ("niri EventStream", ["$NIRI_SOCKET, and the xkb", "registry for layouts"]),
            ("Wayland", ["registry, layer shell,", "one bar per output"]),
            ("modules start", ["battery, pulse, rtnetlink,", "uevents; scripts begin"]),
        ]),
    ]
    loop = d.box(40, 770, 1060, "enter the event loop", ["poll() until SIGTERM, SIGINT or SIGHUP"], "violet")
    for name, x, specs in lanes:
        d.group(x - 16, 82, 282, 660, name, "blue" if name != "System" else "teal")
        chain = d.chain(x, 114, 250, specs, accent="blue" if name != "System" else "teal")
        last = chain[-1]
        d.arrow([last.bottom(), (last.cx, loop.y)], "violet")
    d.note(570, 862, "errors stop the bar; warnings are printed and it starts anyway", anchor="middle")
    return d


# 3. The event loop and what each file descriptor does.
def event_loop():
    d = Diagram("event-loop", 1180, 960, "The event loop",
                "One poll() over every source. Each ready fd updates state; anything that changed marks the bar stale.")
    top = [
        ("poll()", ["every fd below,", "no timeout"], "violet"),
        ("arm timers", ["next tick: CLOCK_REALTIME", "next due: CLOCK_BOOTTIME"], "violet"),
        ("flush", ["sendmsg to the compositor", "(fds ride along)"], "green"),
        ("redraw stale bars", ["compare styled trees,", "draw only what changed"], "blue"),
    ]
    tb = [d.box(40 + 290 * i, 90, 230, t, l, a) for i, (t, l, a) in enumerate(top)]
    for a, b in zip(tb[1:], tb):
        d.arrow([a.left(), b.right()], "violet")

    for x, label in ((190, "file descriptor"), (615, "handler"), (1015, "effect")):
        d.note(x, 218, label.upper(), anchor="middle")
    rows = [
        ("Wayland socket", "compositor events", "wl::Client::receive", "configure, scale, buffer release, pointer input", "redraw, actions"),
        ("signalfd", "CHLD, RTMIN+N, TERM, INT, HUP", "reap / rerun / exit", "waitpid -> Script::exited; RTMIN+N -> Script::rerun", "stale, or exit"),
        ("wall timerfd", "CLOCK_REALTIME, cancel on set", "clock tick", "tzset(), strftime; a clock change re-arms it", "stale"),
        ("interval timerfd", "CLOCK_BOOTTIME", "due modules", "sysfs and /proc reads, net sample, Script::tick", "stale"),
        ("hover timerfd", "CLOCK_MONOTONIC", "tooltip delay", "500 ms resting on a module opens its tooltip", "tooltip"),
        ("niri socket", "EventStream, one JSON line each", "niri::apply", "workspaces, windows, keyboard layouts", "stale"),
        ("uevent socket", "NETLINK_KOBJECT_UEVENT", "power_supply, backlight", "reread battery or backlight; overrun rereads both", "stale"),
        ("script pipes", "one per running script", "drain -> Script::printed", "a line (continuous) or all output (interval)", "stale"),
        ("pulse socket", "PulseAudio native protocol", "pulse::Client::receive", "subscribe event -> device query -> revision", "stale"),
        ("netlink sockets", "rtnetlink, nl80211", "net::Client", "links, addresses, routes, scans; ENOBUFS re-dumps", "stale"),
    ]
    effects = []
    for i, (fd, fdl, h, hl, eff) in enumerate(rows):
        y = 232 + 70 * i
        a = d.box(40, y, 300, fd, [fdl], "teal")
        b = d.box(380, y, 470, h, [hl], "violet")
        c = d.box(890, y, 250, eff, accent="amber" if eff.startswith("stale") else "rose", h=62)
        d.arrow([a.right(), b.left()])
        d.arrow([b.right(), c.left()])
        effects.append(c)
    d.arrow([tb[0].bottom(30), (70, 232)], "violet", "ready fds", (122, 200))
    for c in effects:
        d.arrow([c.right(), (1160, c.cy)], "amber", head=False)
    d.arrow([(1160, effects[-1].cy), (1160, tb[-1].cy), tb[-1].right()], "amber")
    return d


# 4. From a changed module to pixels on screen.
def rendering():
    d = Diagram("rendering", 1180, 910, "Rendering",
                "Only a bar whose styled widget tree changed is drawn; text and pixels are pure integer code.")
    main = d.chain(40, 90, 360, [
        ("stale", ["a module's state changed"], "rose"),
        ("modules::tree", ["window > box sections > labels", "format -> markup -> min/max-length"]),
        ("mark_hover + cascade", ["the widget under the pointer;", "Stylesheet: specificity, inherit"]),
        ("unchanged?", ["equal to what the output shows"], "amber"),
        ("targets()", ["configured, dirty, and a buffer", "the compositor has released"]),
        ("draw::frame", ["to_buffer: logical -> pixels", "measure text, layout::layout", "paint_widget per widget"]),
        ("present", ["attach, damage_buffer, viewport", "or buffer_scale, commit"], "green"),
        ("flush", ["sendmsg: requests and the memfd;", "a release frees the buffer"], "green"),
    ], gap=24)
    skip = d.box(450, main[3].y, 190, "skip the frame", accent="amber", h=main[3].h)
    d.arrow([main[3].right(), skip.left()], "amber", "yes", (425, main[3].cy))
    d.note(main[3].cx + 10, main[4].y - 8, "no")

    d.group(684, 90, 472, 386, "Text", "blue")
    text = d.chain(700, 120, 440, [
        ("markup::parse", ["Pango subset -> attributed runs"]),
        ("Library::get", ["family, weight, italic -> a face"]),
        ("Typeface", ["mmap'd TrueType: cmap, glyf, hmtx", "advances -> glyph positions"]),
        ("rasterize", ["outline -> exact integer coverage", "cached per (glyph, size)"]),
    ], gap=20)
    d.group(684, 506, 472, 312, "Painter", "blue")
    paint = d.chain(700, 536, 440, [
        ("Canvas", ["premultiplied ARGB8888 in shm"]),
        ("draw_box", ["background, linear-gradient,", "borders, rounded coverage 4x4"]),
        ("blend / glyph", ["Porter-Duff over; opaque and", "empty pixels skip the math"]),
    ], gap=20)
    f = main[5]
    d.arrow([f.right(36), (660, f.y + 36), (660, text[0].cy), text[0].left()], "blue", "text", (660, 300))
    d.arrow([f.right(64), (670, f.y + 64), (670, paint[0].cy), paint[0].left()], "blue")
    d.note(1156, 846, "every check of this code is a static_assert", anchor="end")
    return d


# 5. Pointer input: hover and tooltips on the left, clicks and scrolls on the right.
def input_():
    d = Diagram("input", 1180, 910, "Input and tooltips",
                "The pointer drives two paths: resting shows a tooltip, pressing or scrolling runs an action.")
    ptr = d.box(440, 90, 300, "pointer", ["wl_pointer: enter, motion,", "leave, button, axis"], "teal")
    wl = d.box(440, 200, 300, "wl::Client", ["Hover{output, x}", "a queue of PointerEvents"], "violet")
    d.arrow([ptr.bottom(), wl.top()], "teal")

    d.group(24, 288, 372, 524, "Hover", "blue")
    hover = d.chain(40, 318, 340, [
        ("follow_hover", ["hit_widget in the shown tree", "-> the module under the pointer"]),
        ("hover timer", ["a new module: 500 ms delay", "the same module: keep it open"], "rose"),
        ("show_tip", ["tooltip_text(module), sized", "and capped to the output"]),
        ("xdg_popup", ["positioner under the module:", "slide x, flip y; draw_tooltip"], "green"),
    ], gap=34)
    hv = d.box(440, 318, 300, ":hover", ["if a rule uses it: mark the", "widget, redraw the bar"], "amber")
    d.arrow([(wl.x + 80, wl.y + wl.h), (wl.x + 80, 300), (hover[0].cx, 300), hover[0].top()], "violet")
    d.arrow([hover[0].right(), hv.left()], "blue")

    d.group(784, 288, 372, 600, "Press and scroll", "rose")
    take = d.box(800, 318, 340, "take_input", ["button or scroll on a module;", "a press closes the tooltip"], "violet")
    resp = d.box(800, 430, 340, "modules::respond", ["what this module does with", "this input"], "violet")
    d.arrow([(wl.x + 220, wl.y + wl.h), (wl.x + 220, 300), (take.cx, 300), take.top()], "violet")
    d.arrow([take.bottom(), resp.top()], "violet")
    outcomes = [
        ("launch", "sh -c COMMAND: own process group"),
        ("niri act", "FocusWorkspace, non-blocking socket"),
        ("clock action", "mode, shift_up, shift_down, reset"),
        ("volume", "pulse: set the sink volume by step"),
        ("rerun", "custom/*: Script::rerun after a command"),
    ]
    ob = [d.box(830, 542 + 66 * i, 310, t, [l], "rose", h=58) for i, (t, l) in enumerate(outcomes)]
    d.arrow([resp.bottom(10), (resp.x + 10, ob[-1].cy)], "rose", head=False)
    for b in ob:
        d.arrow([(resp.x + 10, b.cy), b.left()], "rose")
    return d


# 6. Where each module's data comes from.
def sources():
    d = Diagram("sources", 1180, 930, "Modules and their sources",
                "Every module asks the kernel, niri or the sound server directly; no daemon sits in between.")
    for x, label in ((220, "source"), (590, "client"), (960, "module, updated on")):
        d.note(x, 104, label.upper(), anchor="middle")
    rows = [
        ("niri IPC", "EventStream: JSON lines on $NIRI_SOCKET", "niri::State", "workspaces, windows, layouts",
         "niri/*", "pushed by niri"),
        ("CLOCK_REALTIME", "localtime_r, strftime, LC_TIME", "Clock", "text per tick", "clock", "the minute (or second)"),
        ("/sys/class/power_supply", "BAT*, AC*; read through ACPI", "read_battery", "status, charge, power",
         "battery", "uevent, and interval"),
        ("/sys/class/backlight", "brightness, max_brightness", "refresh(Backlight)", "largest device by default",
         "backlight", "uevent"),
        ("/proc/stat", "+ loadavg, cpuinfo only if a format uses them", "cpu_usage", "usage since the last sample",
         "cpu", "interval"),
        ("/proc/meminfo", "MemTotal, MemAvailable, swap", "parse_meminfo", "used = total - available",
         "memory", "interval"),
        ("hwmon or thermal zone", "temp*_input, millidegrees", "parse_temperature", "C, F and K", "temperature",
         "interval"),
        ("rtnetlink + nl80211", "and /proc/net/dev for bandwidth", "net::Client", "dumps, events, scans", "network",
         "events, and interval"),
        ("PulseAudio socket", "subscribe to sink and source changes", "pulse::Client", "default sink and source",
         "pulseaudio", "pushed by the server"),
        ("sh -c pipe", "stdout: plain lines or JSON", "modules::Script", "interval or continuous", "custom/*",
         "output, interval, signal"),
        ("the modules inside", "a group draws its children", "Group", "no data of its own", "group/*", "its children"),
    ]
    for i, (s, sl, c, cl, m, ml) in enumerate(rows):
        y = 118 + 72 * i
        a = d.box(40, y, 360, s, [sl], "teal")
        b = d.box(450, y, 280, c, [cl], "violet")
        e = d.box(780, y, 360, m, ["updates: " + ml], "amber")
        d.arrow([a.right(), b.left()], "teal")
        d.arrow([b.right(), e.left()], "violet")
    return d


def main():
    diagrams = [overview(), startup(), event_loop(), rendering(), input_(), sources()]
    errors = [e for dg in diagrams for e in dg.check()]
    if errors:
        print("\n".join(errors), file=sys.stderr)
        return 1
    OUT.mkdir(parents=True, exist_ok=True)
    for dg in diagrams:
        (OUT / f"{dg.name}.svg").write_text(dg.svg())
        print(f"wrote {OUT / dg.name}.svg")
    return 0


if __name__ == "__main__":
    sys.exit(main())
