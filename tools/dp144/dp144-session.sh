#!/bin/bash
# Keep the verified AuBox output active until the monitor or system powers down.
set -euo pipefail

[[ $EUID -eq 0 && $# -le 1 ]] || exit 1
trial=${1:-}
[[ -z $trial || $trial == --test ]] || exit 2
stage=$(cd "$(dirname "$0")" && pwd)
probe=$stage/phxaccel-test/probe-primary-dp
tools='/Library/Application Support/AuBox Displays'
worker=
stopDir=$(/usr/bin/mktemp -d /private/var/run/aubox-dp144.XXXXXX)
stopFile=$stopDir/stop

enabled() {
    [[ $trial == --test || $(/usr/sbin/nvram phxfb-dp144 2>/dev/null | /usr/bin/awk '$1 == "phxfb-dp144" {print $2}') == 1 ]]
}

stop() {
    trap - INT TERM HUP
    if [[ -n $worker ]]; then
        : > "$stopFile"
        wait "$worker" || true
    fi
    exit 0
}
trap stop INT TERM HUP
trap '/bin/rm -f "$stopFile"; /bin/rmdir "$stopDir"' EXIT

while enabled; do
    console=$(/usr/bin/stat -f %Su /dev/console)
    if [[ -n $console && $console != root && $console != loginwindow && $console != _mbsetupuser ]] &&
        [[ $(/usr/sbin/sysctl -n debug.phxfb_primary_dp_mode 2>/dev/null || true) == 60 ]] &&
        "$probe" --display-awake &&
        "$tools/desktop-usbc.sh" --check-ready >/dev/null 2>&1 &&
        [[ $("$tools/fb1cfg" show) == 'online 0 '* ]]; then
        # The firmware upload can return PSP status 0x100 during the first boot
        # attempt. Retry that upload once before attempting to alter scanout.
        if ! /bin/bash "$stage/test-dmcub-4k60.sh" --run; then
            /bin/sleep 2
            /bin/bash "$stage/test-dmcub-4k60.sh" --run || exit 1
        fi
        PHX_DP144_STOP_FILE="$stopFile" PHX_DP144_FIRMWARE_READY=1 /bin/bash "$stage/test-desktop-4k144.sh" --service &
        worker=$!
        wait "$worker" || exit "$?"
        worker=
    fi
    /bin/sleep 5
done
