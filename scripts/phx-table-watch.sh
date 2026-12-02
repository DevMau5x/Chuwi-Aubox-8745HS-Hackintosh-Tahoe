#!/bin/bash
# Watch PhxBringup's fixed-size table occupancy across display power cycles.
#
# Needs the instrumented PhxBringup.kext (the one that exposes debug.phx_maps_* /
# phx_bos_* / phx_host_* / phx_refuse_*). On a stock kext these sysctls do not exist
# and this script says so.
#
#   ./phx-table-watch.sh            # sample every 2 s until Ctrl-C
#   ./phx-table-watch.sh 5          # sample every 5 s
#
# Read the result like this: if maps_used (or bos_used) climbs towards 4096 and does
# NOT fall back after each display off/on cycle, the table is leaking and the next
# allocation is refused whatever its size -- that is the capture abort. The refuse
# counters say which table refused, and by how many calls.
set -u

INTERVAL=${1:-2}

if ! sysctl -n debug.phx_maps_used >/dev/null 2>&1; then
  echo "debug.phx_maps_used is missing: the running PhxBringup.kext is not the instrumented build." >&2
  exit 1
fi

printf '%-8s %8s %8s %8s %8s %10s %8s %8s %8s %8s\n' \
  time maps mapPeak bos bosPeak hostMB mapFull boFull hostCap hostFull
while :; do
  set -- $(sysctl -n debug.phx_maps_used debug.phx_maps_peak \
                     debug.phx_bos_used debug.phx_bos_peak \
                     debug.phx_host_used \
                     debug.phx_refuse_map_full debug.phx_refuse_bo_full \
                     debug.phx_refuse_host_cap debug.phx_refuse_host_full 2>/dev/null)
  [ $# -eq 9 ] || { echo "sysctl read failed" >&2; exit 1; }
  printf '%-8s %8s %8s %8s %8s %10s %8s %8s %8s %8s\n' \
    "$(date +%H:%M:%S)" "$1" "$2" "$3" "$4" "$(($5 / 1048576))" "$6" "$7" "$8" "$9"
  sleep "$INTERVAL"
done