#!/bin/bash
# Keep the boot configuration out of the temporary scanout trial.
set -euo pipefail

case ${1:---check} in
    --check) mode=--check-4k144-desktop ;;
    --run) mode=--4k144-desktop ;;
    --publish) mode=--4k144-desktop-publish ;;
    --service) mode=--4k144-desktop-service ;;
    *) printf 'Usage: sudo bash %s [--check | --run | --publish | --service]\n' "${0##*/}" >&2; exit 2 ;;
esac
[[ $# -le 1 && $EUID -eq 0 ]] || { printf 'Run with sudo.\n' >&2; exit 2; }

stage=$(cd "$(dirname "$0")" && pwd)
probe=$stage/phxaccel-test/probe-primary-dp
original=$(/usr/sbin/sysctl -n debug.phxfb_dbuf)
case $original in
    0|1) ;;
    *) printf 'A different PhxAccel double-buffer trial is active.\n' >&2; exit 1 ;;
esac
ws_before=$(/usr/bin/pgrep -x WindowServer)
inhibitor=
cleanup() {
    local status=$?
    if (( original )) && ! /usr/sbin/sysctl -w "debug.phxfb_dbuf=$original"; then status=1; fi
    if [[ -n $inhibitor ]]; then kill "$inhibitor" 2>/dev/null || true; fi
    exit "$status"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
trap 'exit 129' HUP
if [[ $mode != --4k144-desktop-service ]]; then
    /usr/bin/caffeinate -d -i -s -w $$ &
    inhibitor=$!
fi
if (( original )); then
    /usr/sbin/sysctl -w debug.phxfb_dbuf=0
    if /usr/sbin/sysctl -n debug.phxfb_primary_dp_mode >/dev/null 2>&1; then
        /usr/sbin/sysctl -w debug.phxfb_primary_dp_mode=0 >/dev/null 2>&1 || true
    fi
    for ((attempt=0; attempt<50; ++attempt)); do
        [[ $(/usr/sbin/sysctl -n debug.phxfb_dbuf_state) == 1 ]] || break
        /bin/sleep 0.1
    done
    [[ $(/usr/sbin/sysctl -n debug.phxfb_dbuf_state) != 1 ]] || {
        printf 'The compositor did not return to the original surface. Move a window and retry.\n' >&2
        exit 1
    }
fi
if [[ $mode == --4k144-desktop-publish || $mode == --4k144-desktop-service ]]; then
    [[ $(/usr/sbin/sysctl -n debug.phxfb_primary_dp_mode) == 60 ]] || exit 1
fi
if [[ $mode != --check-4k144-desktop ]]; then
    "$probe" --check-4k144-desktop
    if [[ $mode != --4k144-desktop-service || ${PHX_DP144_FIRMWARE_READY:-0} != 1 ]]; then
        /bin/bash "$stage/test-dmcub-4k60.sh" --run
    fi
fi
"$probe" "$mode"
[[ $(/usr/bin/pgrep -x WindowServer) == "$ws_before" ]]
printf 'WindowServer PID %s remained active.\n' "$ws_before"
