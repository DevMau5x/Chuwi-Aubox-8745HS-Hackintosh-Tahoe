#!/bin/bash
# Drive display off/on cycles and record PhxBringup's table occupancy plus the Metal plugin's
# GTT behaviour after each, to validate the capture-abort fixes.
#
#   ./phx-cycle-test.sh [cycles] [settle-seconds]
#
# IMPORTANT: run this from the CURRENT GUI session, not from a script started before a
# WindowServer restart. A process launched in a GUI session inherits that session's Mach
# bootstrap namespace; when WindowServer is restarted the namespace is torn down and
# `pmset displaysleepnow` then fails with "sysmond service not found", producing cycles that
# silently do nothing. That happened once already and made a run look clean.
#
# Each cycle is therefore VERIFIED against debug.phxagdc_cmds: if the counter did not move, the
# display never power-cycled and the cycle is reported as invalid rather than counted as a pass.
set -u

CYCLES=${1:-12}
SETTLE=${2:-14}
PLOG=${NVMTL_LOG:-/tmp/nvmtl.log}
CRASHDIR=/Library/Logs/DiagnosticReports
# Both wordings matter: "ALSO REFUSED" is the unrecovered failure, "system pool refused it" is the
# refusal the VRAM rescue absorbed. Grepping only the first silently reports zero refusals.
REFPAT='ALSO REFUSED|system pool refused it'

sys() { sysctl -n "$1" 2>/dev/null; }
pcount() { grep -Ec "$2" "$PLOG" 2>/dev/null || true; }
crashes() { ls "$CRASHDIR"/WindowServer-*.ips 2>/dev/null | wc -l | tr -d ' '; }

for s in debug.phxagdc_cmds debug.phx_maps_used; do
  sys "$s" >/dev/null || { echo "sysctl $s missing: is the instrumented PhxBringup.kext installed?" >&2; exit 1; }
done

WS=$(pgrep -x WindowServer | head -1)
C0=$(crashes)
A0=$(sys debug.phxagdc_cmds)
echo "start $(date +%H:%M:%S) windowserver=$WS crashes=$C0 agdc=$A0 cycles=$CYCLES settle=${SETTLE}s"
echo "baseline plugin log: $(pcount "$PLOG" 'took VRAM below the soft headroom') rescues, $(pcount "$PLOG" "$REFPAT") system refusals"

good=0; bad=0
for i in $(seq 1 "$CYCLES"); do
  AB=$(sys debug.phxagdc_cmds)
  pmset displaysleepnow 2>/dev/null
  sleep 6
  caffeinate -u -t 1 2>/dev/null
  sleep "$SETTLE"
  AA=$(sys debug.phxagdc_cmds)
  C=$(crashes); W=$(pgrep -x WindowServer | head -1)
  R=$(pcount "$PLOG" 'took VRAM below the soft headroom')
  F=$(pcount "$PLOG" "$REFPAT")
  S=$(pcount "$PLOG" 'SPILLED to system memory')
  M=$(sys debug.phx_maps_used); MP=$(sys debug.phx_maps_peak); B=$(sys debug.phx_bos_used)
  if [ "$AA" -gt "$AB" ]; then V=ok; good=$((good + 1)); else V="NO-CYCLE"; bad=$((bad + 1)); fi
  echo "cycle $i $(date +%H:%M:%S) [$V agdc $AB->$AA] ws=$W crashes=$C rescues=$R sysrefused=$F spilled=$S maps=$M/$MP bos=$B"
  if [ "$C" != "$C0" ]; then
    echo "ABORT: a new WindowServer crash report appeared at cycle $i ($C0 -> $C)"
    ls -t "$CRASHDIR"/WindowServer-*.ips 2>/dev/null | head -1
    exit 2
  fi
  if [ -n "$W" ] && [ "$W" != "$WS" ]; then echo "WindowServer pid changed $WS -> $W"; WS=$W; fi
done

echo "---"
# The aborting capture lands AFTER the display comes back, not during the settle window: a run once
# reported PASS at 22:40:58 and WindowServer aborted at 22:41:07, nine seconds later. Wait out that
# tail and re-check before declaring anything.
GRACE=${GRACE:-25}
echo "grace ${GRACE}s - the fatal capture can land after the last cycle's settle"
sleep "$GRACE"
C=$(crashes); W=$(pgrep -x WindowServer | head -1)
echo "after grace: crashes=$C windowserver=$W"
echo "done $(date +%H:%M:%S): $good verified cycles, $bad invalid, $((C - C0)) new crash reports"
echo "final plugin log: $(pcount "$PLOG" 'took VRAM below the soft headroom') rescues, $(pcount "$PLOG" "$REFPAT") system refusals"
if [ "$good" -eq 0 ]; then echo "WARNING: no cycle actually power-cycled the display - this run proved nothing"; exit 3; fi
if [ "$((C - C0))" -ne 0 ]; then
  echo "FAIL: $((C - C0)) new WindowServer crash report(s)"
  ls -t "$CRASHDIR"/WindowServer-*.ips 2>/dev/null | head -1
  exit 2
fi
[ -n "$W" ] && [ "$W" = "$WS" ] && echo "PASS: no WindowServer abort, pid unchanged" || { echo "FAIL: WindowServer pid changed $WS -> $W (it restarted)"; exit 2; }