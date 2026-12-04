#!/bin/bash
# Display-wake surface refresh (GPU stays ON; no bring-up). Re-deliver mode change + re-arm dbuf
# so WindowServer's capture/composite IOSurfaces are re-imported after a display power-cycle.
exec >>/var/log/phxwake.log 2>&1
echo "== $(date '+%F %T') display-wake refresh"
sysctl -w debug.nvaccel_vm_sticky=1 >/dev/null 2>&1
sysctl -w debug.nvaccelfb=2 >/dev/null 2>&1   # family sweep: re-import ALL surfaces incl. capture
sysctl -w debug.nvaccelfb=9 >/dev/null 2>&1
sysctl -w debug.nvaccelfb=4 >/dev/null 2>&1
sysctl -w debug.phxfb_dbuf=1 >/dev/null 2>&1
sysctl -w debug.phxfb_timing=1 >/dev/null 2>&1
echo "display-wake refresh done"
