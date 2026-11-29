#!/bin/sh
# Profiles an idle niri-bar, leaving startup (font scan, config, first frames) out.
#
#   bench/profile.sh [BINARY] [SECONDS]      defaults: ./build/niri-bar 60
#
# Starts the bar itself, so it needs no ptrace or perf_event_paranoid changes. Run it with
# no other niri-bar running. Writes /tmp/niri-bar.{perf,strace} and prints three summaries.

set -eu
BIN=${1:-./build/niri-bar}
WINDOW=${2:-60}
SKIP=15

pkill -x niri-bar 2>/dev/null && sleep 1

echo "perf: $SKIP s startup + $WINDOW s idle" >&2
perf record -q -e cpu-clock -F 999 -g -D $((SKIP * 1000)) -o /tmp/niri-bar.perf "$BIN" &
sleep $((SKIP + WINDOW)); pkill -x niri-bar; wait 2>/dev/null || true

echo "strace: $SKIP s startup + $WINDOW s idle" >&2
strace -tt -o /tmp/niri-bar.strace "$BIN" &
sleep $((SKIP + WINDOW)); pkill -x niri-bar; wait 2>/dev/null || true

echo "== CPU samples by function (idle only) =="
perf report -i /tmp/niri-bar.perf --comm niri-bar --no-children -g none --percent-limit 1 --stdio 2>/dev/null |
	grep -v '^#' | grep -v '^$'

# Seconds since midnight of a -tt timestamp.
idle() { awk -v skip="$SKIP" '
	{ split($1, t, ":"); s = t[1] * 3600 + t[2] * 60 + t[3] }
	NR == 1 { s0 = s }
	s - s0 >= skip'; }

echo; echo "== syscalls (idle only) =="
idle < /tmp/niri-bar.strace | awk '{ sub(/\(.*/, "", $2); n[$2]++ } END { for (k in n) print n[k], k }' | sort -rn

echo; echo "== what poll woke for: fd -> times (idle only) =="
idle < /tmp/niri-bar.strace | grep ' poll(' | grep -o '= [1-9][0-9]* (\[.*\])$' |
	grep -o 'fd=[0-9]*, revents=[A-Z|]*' | sort | uniq -c | sort -rn

echo; echo "== which fd is which (startup log) =="
grep -E ' (socket|connect|bind|timerfd_create|signalfd4|memfd_create|pipe2)\(' /tmp/niri-bar.strace |
	sed 's/^[^ ]* //' | cut -c1-120
