#!/bin/bash
# Display power-cycle stress test for the nullarc capture-surface abort.
#
#   ./display-cycle-test.sh [cycles] [settle_seconds]
#
# Forces the display off/on repeatedly while the GPU stays on, and watches for new
# WindowServer crash reports. This is the documented trigger for
#   CaptureSurfaceMetal::Populate -> ... -> MetalBacking::AbortWithTextureInfo
# which accumulates across cycles, so a clean first cycle proves nothing -- run enough.
#
# For the strongest reproduction, leave video playing (e.g. YouTube in a browser)
# before starting. System sleep is held off so only the display power-cycles.
set -uo pipefail

CYCLES=${1:-12}
SETTLE=${2:-6}
REPORTS=/Library/Logs/DiagnosticReports
OFF=4

count_reports() { ls "$REPORTS"/WindowServer-*.ips 2>/dev/null | wc -l | tr -d ' '; }
newest_report() { ls -t "$REPORTS"/WindowServer-*.ips 2>/dev/null | head -1; }

BASE=$(count_reports)
echo "baseline: $BASE WindowServer reports; $CYCLES cycles, ${SETTLE}s settle"
echo "plugin: $(ls -l /System/Library/CoreServices/CoreTypes.bundle/Contents/Library/PhxGPU/NVMTLDriver.bundle/Contents/MacOS/NVMTLDriver | awk '{print $5" bytes  "$6" "$7" "$8}')"

# Hold off system sleep so a hibernate cannot confound the display-cycle result.
caffeinate -i -w $$ &
CAF=$!
trap 'kill $CAF 2>/dev/null' EXIT

CRASHED=0
CAPWARN=0
for i in $(seq 1 "$CYCLES"); do
  pmset displaysleepnow 2>/dev/null
  sleep "$OFF"
  caffeinate -u -t 2 2>/dev/null   # declare user activity: wakes the display
  sleep "$SETTLE"

  # Drive the capture path directly. If this is refused (Screen Recording permission, or a
  # broken capture path) the cycle still runs but is NOT driving capture -- say so once, so a
  # clean result is not mistaken for a capture-path pass.
  if screencapture -x /tmp/phxcap-$i.png 2>/dev/null && [ -f /tmp/phxcap-$i.png ]; then
    rm -f /tmp/phxcap-$i.png
  elif [ "$CAPWARN" = 0 ]; then
    echo "  NOTE: screencapture refused - capture path not driven by this test."
    echo "        Leave video playing for the documented reproduction."
    CAPWARN=1
  fi

  NOW=$(count_reports)
  if [ "$NOW" -gt "$BASE" ]; then
    R=$(newest_report)
    echo "cycle $i/$CYCLES: CRASH  ($BASE -> $NOW)"
    echo "  report: $R"
    grep -oE 'CaptureSurfaceMetal[A-Za-z:]*|MetalBacking::[A-Za-z]*|MetalIOSurfaceBacking::[A-Za-z]*' "$R" 2>/dev/null | sort -u | sed 's/^/  /'
    CRASHED=1
    BASE=$NOW
  else
    echo "cycle $i/$CYCLES: clean"
  fi
done

echo "---"
if [ "$CRASHED" = 0 ]; then
  echo "RESULT: $CYCLES display power-cycles, no WindowServer abort."
else
  echo "RESULT: WindowServer aborted during the run (see cycles above)."
fi
exit "$CRASHED"