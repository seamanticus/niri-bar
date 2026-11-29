---
title: Benchmarks
nav_order: 11
---

# Benchmarks
{: .no_toc }

1. TOC
{:toc}

## Results

Both bars ran side by side on the same machine (AMD Strix Halo laptop, 32 threads),
with **the same config and stylesheet**, the same scripts, and the machine idle.

| | niri-bar | Waybar | |
|---|---|---|---|
| Private memory | **0.8 MB** | 11.9 MB | 15x less |
| Proportional memory (PSS) | **4.6 MB** | 33.1 MB | 7x less |
| Resident memory | 11.4 MB | 67.9 MB | 6x less |
| Heap | **0.8 MB** | 11.5 MB | 14x less |
| Idle CPU | **0.12 %** | 0.18-0.30 % | 1.5-2.5x less |
| Threads | **1** | 20 | |
| Wake-ups per minute | **85** | 197-547 | 2-6x fewer |
| Binary | **~500 KB** | 3.3 MB | |
| Shared libraries | **5** | 115 | |

Waybar's numbers vary between runs more than niri-bar's; both ranges are from runs
on the same day.

### What the columns mean

- **Private memory** (`Private_Dirty` in `smaps_rollup`): memory only this process
  holds, which goes away when it exits. This is the honest cost.
- **PSS**: resident memory, with shared pages divided among the processes that share them.
- **Resident**: every page mapped in, including shared libraries and font files. For
  niri-bar most of it is font files (each JetBrains Mono weight in use maps about 2 MB
  of page cache), which the kernel can drop and reload and which other programs using
  the same fonts share.
- **Wake-ups**: context switches of every thread, per minute. A bar that wakes less
  lets the CPU stay in deep idle states longer, which is battery life.

The config behind these numbers updates cpu every second, memory, temperature and
network every 5 s, and the battery every 30 s. About 60 of niri-bar's 85 wake-ups a
minute are that one-second cpu module, so a 5-second interval should bring the total
near 30 (not measured).

## Running them yourself

The scripts are in `bench/` and read only `/proc`.

### Side by side

```sh
./build/niri-bar &
waybar &
bench/measure.sh 120          # seconds; leave the machine idle
```

Give Waybar the same config (`waybar -c ~/.config/niri-bar/config.jsonc -s ...`), or
the comparison measures two different bars.

### Where the time goes

```sh
bench/profile.sh ./build/niri-bar 60
```

starts niri-bar under `perf` and then `strace` (so it needs no ptrace or perf
permissions), ignores the first 15 seconds of startup, and prints:

1. CPU samples by function,
2. system calls by count,
3. which file descriptor woke each `poll`,
4. which descriptor is which.

## How the numbers came down

The first measured build used *more* CPU than Waybar (0.40 % against 0.18 %). Profiling
found three causes, each fixed and measured:

| Finding | Fix | Effect |
|---|---|---|
| The interval timer fired up to eight times per second boundary: glibc's `time()` reads a coarse clock that lags the timer's, so the next deadline was already past | read the precise clock (`clock_gettime`) | wake-ups 158 to 124 per minute |
| 48 % of samples blended pixels, converting each colour once per pixel | skip opaque and empty pixels, convert once per colour, skip unchanged frames | frames 59 to 9 per minute |
| 7 % of samples were the kernel printing `/proc/cpuinfo`, which no format used | read `/proc/loadavg` and `/proc/cpuinfo` only for formats that use them | |

Together: **0.40 % to 0.12 %**. The optimisation level turned out to matter little once
the work itself was gone, so the bar is built for size (`-Os`, link-time optimisation):

| Build | Binary |
|---|---|
| `-O3` | 1236 KB |
| `-O2` | 1020 KB |
| `-Os -flto` | 652 KB |
| `-Os -flto`, without `std::print` | ~500 KB |
