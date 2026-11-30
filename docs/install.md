---
title: Install
nav_order: 2
---

# Install
{: .no_toc }

1. TOC
{:toc}

## Requirements

- **GCC 16 or newer** and **CMake 3.30 or newer**.
- **niri**, and a Linux kernel. Nothing else: there are no libraries to install.

At runtime niri-bar needs `$WAYLAND_DISPLAY` and `$NIRI_SOCKET`, which niri sets for
everything it starts.

## Install

```sh
git clone https://github.com/seamanticus/niri-bar
cd niri-bar
cmake -B build && cmake --build build
sudo cmake --install build
```

This builds only the bar, optimised for size (about 500 KB), and installs it as
`/usr/local/bin/niri-bar`. The test suite, the tools and other build options are on
[Development builds]({{ site.baseurl }}{% link development.md %}).

## Configure

niri-bar looks for its files in `$XDG_CONFIG_HOME/niri-bar/` (usually
`~/.config/niri-bar/`):

| File | Purpose |
|---|---|
| `config` or `config.jsonc` | The bar and its modules, in Waybar's JSONC format. If both exist, `config` wins. |
| `style.css` | The stylesheet, in the GTK-CSS subset described on [Styling]({{ site.baseurl }}{% link styling.md %}). |

`config.jsonc` exists so editors recognise the file and lint it as JSON with comments.

Coming from Waybar? Copy your files and read [Migrating]({{ site.baseurl }}{% link migrating.md %}):

```sh
mkdir -p ~/.config/niri-bar
cp ~/.config/waybar/config  ~/.config/niri-bar/config.jsonc
cp ~/.config/waybar/style.css ~/.config/niri-bar/style.css
sed -i 's/#waybar/#niri-bar/g' ~/.config/niri-bar/style.css
```

Or start from one of the [example bars]({{ site.baseurl }}{% link gallery.md %}).

Other paths can be given on the command line:

```sh
niri-bar -c path/to/config -s path/to/style.css
```

## Start it with niri

Add one line to `~/.config/niri/config.kdl`:

```kdl
spawn-at-startup "niri-bar"
```

and remove the `spawn-at-startup "waybar"` line if there is one.

### Restarting

niri-bar reads its config once at startup. After editing it:

```sh
pkill -x niri-bar; niri msg action spawn -- niri-bar
```

### Signals

| Signal | Effect |
|---|---|
| `SIGRTMIN+N` | Runs every `custom/*` module with `"signal": N` again (as Waybar). |
| `SIGTERM`, `SIGINT`, `SIGHUP` | Exits cleanly, stopping every script it started. |
| `SIGUSR1`, `SIGUSR2` | Ignored. Waybar toggles and reloads on these; niri-bar does neither but will not die if an old keybinding sends them. |

So a Waybar keybinding like `pkill -SIGRTMIN+1 waybar` becomes
`pkill -SIGRTMIN+1 niri-bar`.

## Diagnostics

Errors and warnings go to standard error, as `file:line:column: kind: message`:

```
/home/you/.config/niri-bar/config.jsonc:42:9: warning: section "custom/old" is not in any modules list
```

An **error** stops the bar from starting. A **warning** names something that will be
ignored, such as an unsupported key or CSS property, and the bar starts anyway.
When niri starts the bar, its standard error ends up in the journal:
`journalctl --user -b | grep niri-bar`.

To check a config without starting a bar, build `niri-bar-check` (see
[Development builds]({{ site.baseurl }}{% link development.md %}#tools)).

## Uninstall

```sh
sudo rm /usr/local/bin/niri-bar
```
