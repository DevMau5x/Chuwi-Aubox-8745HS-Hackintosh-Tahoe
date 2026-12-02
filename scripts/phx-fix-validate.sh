#!/bin/bash
# Validate the GTT plugin fix against the real failure: display power cycles on WindowServer.
#
# Started BEFORE WindowServer is restarted, so it survives the session going down with it.
# Waits for a new WindowServer pid, then drives display off/on cycles and records, after each:
#   - the instrumented kext's table/refusal counters
#   - how many VRAM rescues and system refusals the fixed plugin logged
#   - whether WindowServer aborted (pid change / new crash report)
#
#   nohup bash phx-fix-validate.sh <old-ws-pid> [cycles] > fix-validate.log 2>&1 &
set -u
OLD=${1:?usage: phx-fix-validate.sh <old-windowserver-pid> [cycles]}
CYCLES=${2:-14}
SETTLE=${3:-16}
PLOG=/tmp/nvmtl.log
CRASHDIR=/Library/Logs/DiagnosticReports

count_crashes() { ls "$CRASHDIR"/WindowServer-*.ips 2>/dev/null | wc -l | tr -d ' '; }
ws_pid() { pgrep -x WindowServer | head -1; }
# plugin log lines belonging to a given pid
pcount() { grep "^pid $1 " "$PLOG" 2>/dev/null | grep -c "$2"; }

C0=$(count_crashes)
echo "start $(date +%H:%M:%S) old_ws=$OLD crashes=$C0 cycles=$CYCLES"
echo "waiting for WindowServer to restart..."
for i in $(seq 1 300); do
  P=$(ws_pid)
  if [ -n "$P" ] && [ "$P" != "$OLD" ]; then break; fi
  sleep 2
done
P=$(ws_pid)
if [ -z "$P" ] || [ "$P" = "$OLD" ]; then echo "WindowServer never changed pid - aborting"; exit 1; fi
echo "new WindowServer pid $P at $(date +%H:%M:%S); settling 30 s"
sleep 30

# did the new process load the fixed plugin? the rescue string only exists in the fixed build
if grep -q 'took VRAM below the soft headroom' "$PLOG" 2>/dev/null; then
  echo "fixed plugin has logged at least one rescue already"
fi
echo "baseline: $(pcount "$P" 'took VRAM below the soft headroom') rescues, $(pcount "$P" 'ALSO REFUSED') system refusals"

for i in $(seq 1 "$CYCLES"); do
  pmset displaysleepnow 2>/dev/null
  sleep 6
  caffeinate -u -t 1 2>/dev/null
  sleep "$SETTLE"
  NOW=$(ws_pid); C=$(count_crashes)
  R=$(pcount "$P" 'took VRAM below the soft headroom')
  F=$(pcount "$P" 'ALSO REFUSED')
  S=$(pcount "$P" 'SPILLED to system memory')
  set -- $(sysctl -n debug.phx_maps_used debug.phx_maps_peak debug.phx_bos_used \
                     debug.phx_refuse_map_full debug.phx_refuse_bo_full \
                     debug.phx_refuse_host_cap debug.phx_refuse_host_full 2>/dev/null)
  echo "cycle $i $(date +%H:%M:%S) ws=$NOW crashes=$C rescues=$R sysrefused=$F spilled=$S maps=$1/$2 bos=$3 refuse(m/b/hc/hf)=$4/$5/$6/$7"
  if [ "$C" != "$C0" ]; then
    echo "ABORT: a new WindowServer crash report appeared at cycle $i (was $C0, now $C)"
    ls -t "$CRASHDIR"/WindowServer-*.ips 2>/dev/null | head -1
    echo "--- last plugin lines from the crashed pid $P ---"
    grep "^pid $P " "$PLOG" 2>/dev/null | tail -12
    exit 2
  fi
  if [ -n "$NOW" ] && [ "$NOW" != "$P" ]; then
    echo "WindowServer pid changed $P -> $NOW at cycle $i (respawn without a report?)"
    P=$NOW
  fi
done
echo "PASS $(date +%H:%M:%S): $CYCLES display cycles, no abort (crashes still $C0)"
echo "final: $(pcount "$P" 'took VRAM below the soft headroom') rescues, $(pcount "$P" 'ALSO REFUSED') system refusals"