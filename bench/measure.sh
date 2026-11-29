#!/bin/sh
# Compares niri-bar and Waybar while both run, side by side, on the same screen and config.
#
#   bench/measure.sh [SECONDS]        default 120
#
# Start both first, e.g.
#   ./build/niri-bar &   waybar &
# then leave the machine idle for the window. Each bar is measured as its own process only:
# the scripts both bars run are the same and are left out. Reads /proc; needs nothing else.

set -eu
WINDOW=${1:-120}
HZ=$(getconf CLK_TCK)

pid_of() { pgrep -x "$1" | head -n 1; }

field() { awk -v k="$2:" '$1 == k { print $2 }' "/proc/$1/status"; }
pss() { awk '$1 == "Pss:" { print $2 }' "/proc/$1/smaps_rollup" 2>/dev/null || echo 0; }
# Memory only this process holds (heap, stacks, written data). Unlike resident, it leaves out
# shared libraries and mapped fonts, which the kernel can share or drop and reload.
private() { awk '$1 == "Private_Dirty:" { print $2 }' "/proc/$1/smaps_rollup" 2>/dev/null || echo 0; }
cpu() { sed 's/.*) //' "/proc/$1/stat" | awk '{ print $12 + $13 }'; }
# Every thread's switches: /proc/PID/status counts only the main thread.
switches() { cat /proc/"$1"/task/*/status | awk '$1 ~ /ctxt_switches:/ { n += $2 } END { print n }'; }
mb() { awk -v k="$1" 'BEGIN { printf "%.1f", k / 1024 }'; }

for bar in niri-bar waybar; do
	[ -n "$(pid_of "$bar")" ] || { echo "$bar is not running" >&2; exit 1; }
done

N=$(pid_of niri-bar) W=$(pid_of waybar)
c0n=$(cpu "$N") c0w=$(cpu "$W") s0n=$(switches "$N") s0w=$(switches "$W")
echo "measuring for $WINDOW s; leave the machine idle" >&2
sleep "$WINDOW"
c1n=$(cpu "$N") c1w=$(cpu "$W") s1n=$(switches "$N") s1w=$(switches "$W")

printf '%-10s %9s %9s %9s %9s %8s %8s %12s\n' "" resident PSS private heap CPU threads "wake-ups/min"
row() {
	pid=$1 c0=$2 c1=$3 s0=$4 s1=$5
	printf '%-10s %6s MB %6s MB %6s MB %6s MB %6s %% %8s %12s\n' "$6" \
		"$(mb "$(field "$pid" VmRSS)")" "$(mb "$(pss "$pid")")" "$(mb "$(private "$pid")")" "$(mb "$(field "$pid" RssAnon)")" \
		"$(awk -v d=$((c1 - c0)) -v hz="$HZ" -v w="$WINDOW" 'BEGIN { printf "%.2f", 100 * d / hz / w }')" \
		"$(field "$pid" Threads)" \
		"$(awk -v d=$((s1 - s0)) -v w="$WINDOW" 'BEGIN { printf "%.1f", 60 * d / w }')"
}
row "$N" "$c0n" "$c1n" "$s0n" "$s1n" niri-bar
row "$W" "$c0w" "$c1w" "$s0w" "$s1w" waybar

echo
for bar in niri-bar waybar; do
	bin=$(readlink -f "/proc/$(pid_of "$bar")/exe")
	printf '%-10s binary %6s KB, %3s shared libraries\n' "$bar" "$(( $(stat -c %s "$bin") / 1024 ))" \
		"$(ldd "$bin" | grep -c '=>')"
done
