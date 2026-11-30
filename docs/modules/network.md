---
title: network
parent: Modules
nav_order: 10
---

# network

The interface carrying the default route (or one you name), its wifi network,
addresses and bandwidth.

```jsonc
"network": {
    "interval": 5,
    "format-wifi":         " {essid} ({signalStrength}%)",
    "format-ethernet":     " {ipaddr}/{cidr}",
    "format-disconnected": " offline",
    "tooltip-format-wifi": "{essid}  {frequency} GHz\n↓ {bandwidthDownBytes}  ↑ {bandwidthUpBytes}",
    "on-click": "iwgtk"
}
```

## How it watches

niri-bar talks to the kernel directly, with no NetworkManager, iwd or D-Bus in between:

- **rtnetlink** reports links, addresses and routes as they change, so plugging a cable,
  joining a network or a VPN coming up shows at once.
- **nl80211** gives the wifi network's name, signal and frequency, once per `interval`.
- **`/proc/net/dev`** gives the byte counters for bandwidth, once per `interval`.

If the kernel drops events (a burst of route changes can overflow the socket), niri-bar
notices and dumps the whole state again. A request whose reply never comes is retried
after two intervals, so the module cannot get stuck.

## Keys

| Key | Default | Meaning |
|---|---|---|
| `interval` | `60` | Seconds between wifi and bandwidth samples. Link changes arrive at once regardless. |
| `interface` | the default route's | An interface name or a wildcard (`"wl*"`, `"enp?s0"`). |
| `family` | `"ipv4"` | Which address `{ipaddr}` shows: `"ipv4"`, `"ipv6"` or `"ipv4_6"` (both, one per line). |
| `states` | none | Named thresholds on the wifi signal strength. |
| `format-<status>` | - | `format-wifi`, `format-ethernet`, `format-linked`, `format-disconnected`. |
| `tooltip-format-<status>` | - | The same, for the tooltip. |

Plus the [label keys]({{ site.baseurl }}{% link configuration.md %}#keys-every-label-module-accepts).
An empty `format-disconnected` hides the module while offline.

## Status

| Status | Class | When |
|---|---|---|
| `wifi` | `.wifi` | an address, and an associated wifi network |
| `ethernet` | `.ethernet` | an address, no wifi network (wired, or a tunnel) |
| `linked` | `.linked` | carrier but no address yet |
| `disconnected` | `.disconnected` | no interface, or no carrier |

## Format fields

| Field | Value |
|---|---|
| `{ifname}`, `{}` | The interface, e.g. `wlan0`. |
| `{essid}` | The wifi network's name. |
| `{bssid}` | The access point's address. |
| `{signalStrength}` | Signal, 0-100. |
| `{signaldBm}` | Signal in dBm. |
| `{signalStrengthApp}` | Waybar's words for the signal: `Great Connectivity` ... `Poor Connectivity`. |
| `{frequency}` | The channel's frequency in GHz, e.g. `5.2`. |
| `{ipaddr}` | The address (see `family`). |
| `{gwaddr}` | The default gateway. |
| `{cidr}`, `{cidr6}` | Prefix length, IPv4 and IPv6. |
| `{netmask}`, `{netmask6}` | The netmask, IPv4 and IPv6. |
| `{linkSpeed}` | A wired link's speed, e.g. `1Gb/s`. |
| `{bandwidthDownBytes}`, `{bandwidthUpBytes}`, `{bandwidthTotalBytes}` | Rate in bytes per second, scaled: `512B/s`, `3.4MB/s`. |
| `{bandwidthDownBits}`, `{bandwidthUpBits}`, `{bandwidthTotalBits}` | The same in bits: `27.2Mb/s`. |
| `{bandwidthDownOctets}`, `{bandwidthUpOctets}`, `{bandwidthTotalOctets}` | The same in octets: `3.4Mo/s`. |
| `{bandwidthDownBytesCompact}`, `{bandwidthUpBytesCompact}` | Without decimals below a kilobyte, e.g. `3.4MB`. |
| `{icon}` | From `format-icons`: an object keyed by status, a list by signal. |

The default format is `{ifname}`; the default tooltip repeats the label's format.
Network names are escaped before they go into markup.

## CSS

`label#network`, with the status class and the signal state class.

## Differences from Waybar

- Signal strength from dBm is computed in exact integers: -56 dBm is 64 %, where
  Waybar's floating point gives 63 %.
- `rfkill`, `format-disabled` and `{bandwidth*Compact}` beyond the two above are not
  provided.
