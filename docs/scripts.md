---
title: Scripts
nav_order: 8
---

# Scripts

`custom/*` modules run your scripts; the [module page]({{ site.baseurl }}{% link modules/custom.md %}) has
every key. This page is about writing scripts that look good and cost little.

## Pick the right mode

**Continuous** (no `interval`) when the value changes on its own schedule: the script
waits, prints a line when something changes, and costs nothing in between. niri-bar is
asleep in `poll()` until the line arrives.

```sh
#!/bin/sh
# Prints the VPN state whenever it changes.
ip monitor link | while read -r _; do
    if ip link show wg0 >/dev/null 2>&1; then echo '{"text": "VPN", "class": "on"}'
    else echo '{"text": "", "class": "off"}'; fi
done
```

**Interval** when you have to ask: a command that answers and exits. Each run is a fork
and exec of `sh` and whatever it calls, so keep the interval as long as the value allows.

```jsonc
"custom/updates": { "exec": "checkupdates | wc -l", "interval": 21600, "signal": 1 }
```

**Signals** refresh a module on demand, from a keybinding or another script:

```sh
pkill -SIGRTMIN+1 niri-bar     # runs custom/updates now
```

## JSON output

Use `"return-type": "json"` to give text, tooltip and classes at once:

```sh
printf '{"text": "%s", "tooltip": "%s", "class": "%s"}\n' "$price" "$details" "$trend"
```

- `\n` inside a JSON string is a line break in the tooltip.
- The class lets the stylesheet react: `#custom-crypto.down { color: #ff5555; }`.
- Escape `"` and `\` in values you did not write; `jq -c -n --arg t "$text" '{text: $t}'`
  does it for you.

## Network calls

A script that fetches something should:

- **time out** (`curl -m 15`); niri-bar replaces a run that is still going after two
  intervals, but a timeout gives a cleaner result;
- **cache** what it fetched, and print the cache when the network is down, with a class
  such as `stale` so the bar can grey it out;
- **not print partial output** on failure: exit non-zero instead, and the module hides,
  or print the cached value.

## Hiding

A module hides when its text is empty, and when a run exits non-zero. Print nothing
(or `{"text": ""}`) to hide on purpose.

## Clicks

`on-click*` and `on-scroll-*` run any command. After one runs, `exec` runs again
(`exec-on-event`, on by default), so a click that changes something shows the change
at once:

```jsonc
"custom/mic": {
    "exec": "pactl get-source-mute @DEFAULT_SOURCE@ | grep -q yes && echo  || echo ",
    "interval": 60,
    "on-click": "pactl set-source-mute @DEFAULT_SOURCE@ toggle"
}
```

## What a script sees

- `/bin/sh -c` with your `exec`, in niri-bar's environment and working directory (as niri started it).
- Standard input: `/dev/null`. Standard output: niri-bar. Standard error: niri-bar's,
  so `journalctl --user` shows your script's errors.
- Its own process group, stopped as a whole when the module restarts or niri-bar exits.
- No signals blocked, default handlers.
