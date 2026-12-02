#!/bin/bash
# Measure real display throughput: run the synthetic animation and report frames/s plus PhxAccel's
# IOSurface copy times. Use it BEFORE and AFTER hibernation to check graphics performance is unchanged.
#
#   ./phx-fps.sh [seconds] [label]
#
# The animation must run in the logged-in GUI session. This tries a direct launch first (works when
# called from a process already in that session) and falls back to `launchctl asuser` under sudo.
# If no frames are counted it says so and exits non-zero rather than printing a misleading 0 fps.
set -u

S=${1:-12}; L=${2:-run}
ANIM=${ANIM:-/Users/k/hackintosh-work/radv-work/anim-test/anim}
[ -x "$ANIM" ] || { echo "no anim binary at $ANIM (build anim.m first)" >&2; exit 1; }

for s in debug.nvaccel_iop_ok debug.nvaccel_iop_copy_us_sum; do
  sysctl -n "$s" >/dev/null 2>&1 || { echo "sysctl $s missing - is PhxAccel loaded?" >&2; exit 1; }
done

U=$(stat -f %u /dev/console); N=$(stat -f %Su /dev/console)
[ "$N" = root ] && { echo "$L: nobody logged in at the console" >&2; exit 1; }

# Try a direct launch; if the counters do not move in 3 s, relaunch inside the console user's session.
"$ANIM" $((S + 8)) >/tmp/anim.log 2>&1 &
AP=$!
sleep 3
a=$(sysctl -n debug.nvaccel_iop_ok)
sleep 2
if [ "$(sysctl -n debug.nvaccel_iop_ok)" -le "$a" ]; then
  kill $AP 2>/dev/null
  if [ "$(id -u)" = 0 ]; then
    launchctl asuser "$U" sudo -u "$N" "$ANIM" $((S + 8)) >/tmp/anim.log 2>&1 &
  else
    echo "$L: direct launch produced no frames; re-run with sudo so it can use launchctl asuser" >&2
    exit 1
  fi
  sleep 3
fi

a=$(sysctl -n debug.nvaccel_iop_ok)
s=$(sysctl -n debug.nvaccel_iop_copy_us_sum)
t0=$(ps -o time= -p "$(pgrep -x WindowServer | head -1)" 2>/dev/null | tr -d ' ')
sleep "$S"
b=$(sysctl -n debug.nvaccel_iop_ok)
e=$(sysctl -n debug.nvaccel_iop_copy_us_sum)
t1=$(ps -o time= -p "$(pgrep -x WindowServer | head -1)" 2>/dev/null | tr -d ' ')

n=$((b - a))
if [ "$n" -le 0 ]; then
  echo "$L: NO FRAMES counted - the animation did not run in the GUI session. This measured nothing." >&2
  exit 2
fi
echo "$L: $((n / S)) fps ($n frames in ${S}s), copy avg $(((e - s) / n)) us, max $(sysctl -n debug.nvaccel_iop_copy_us_max) us, WS cpu $t0 -> $t1"

# Do not leave the load generator running: an overlapping instance from a previous invocation
# depresses the next run's fps and makes a before/after comparison meaningless.
pkill -f "$ANIM" 2>/dev/null
sleep 2
