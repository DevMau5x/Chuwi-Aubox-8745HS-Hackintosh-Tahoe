#!/bin/bash
set -euo pipefail
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
[[ $EUID -eq 0 && $# -eq 1 && ( $1 == 60 || $1 == 144 ) ]] || exit 2
rate=$1
stage=$(cd "$(dirname "$0")" && pwd)
script="$stage/desktop-usbc.sh"
lock=/private/var/run/aubox-usbc-menu.lock
mkdir "$lock" || { echo "A display switch is already in progress."; exit 1; }
trap 'rmdir "$lock"' EXIT
state=$("$stage/fb1cfg" show) || { echo "The experimental USB-C framebuffer is unavailable on this boot."; exit 1; }
previous=
case "$state" in
    "online 1 "*"  60.000 Hz "*) previous=60 ;;
    "online 1 "*"  144.000 Hz "*) previous=144 ;;
    "online 0 "*) ;;
    *) echo "Unexpected USB-C framebuffer state."; exit 1 ;;
esac
[[ $previous != "$rate" ]] || exit 0
"$script" --check-ready
if [[ $previous ]]; then
    pid=$(ps -axo pid=,uid=,command= | awk -v cmd="/bin/bash $script $previous" -v service="/bin/bash /Library/Application Support/AuBox Displays/desktop-usbc.sh $previous" '
        $2 == 0 { pid=$1; sub(/^ *[0-9]+ +[0-9]+ +/, ""); if ($0 == cmd || $0 == service) print pid }')
    [[ $pid =~ ^[0-9]+$ ]] || { echo "Could not identify the active USB-C session."; exit 1; }
    # Managed workers also check this stop request if TERM was inherited ignored.
    touch "/private/var/run/aubox-usbc-stop.$pid"
    kill -TERM "$pid" 2>/dev/null || true
    for ((i=0;i<60;i++)); do
        kill -0 "$pid" 2>/dev/null || break
        sleep 0.1
    done
    if kill -0 "$pid" 2>/dev/null; then
        rm -f "/private/var/run/aubox-usbc-stop.$pid"
        echo "The old USB-C worker could not stop. Rearm the experimental framebuffer and restart once to replace it."
        exit 1
    fi
    rm -f "/private/var/run/aubox-usbc-stop.$pid"
fi
start_mode() {
    local target=$1 log child current
    log=$(mktemp /private/tmp/aubox-switch.XXXXXX)
    child=$(/usr/bin/python3 - "$script" "$target" "$log" <<'LAUNCH'
import os
import signal
import subprocess
import sys

script, target, logfile = sys.argv[1:]
signal.signal(signal.SIGTERM, signal.SIG_DFL)
signal.pthread_sigmask(signal.SIG_UNBLOCK, {signal.SIGTERM})
with open(logfile, "ab") as output:
    worker = subprocess.Popen(
        ["/bin/bash", script, target],
        env={**os.environ, "AUBOX_MENU_STAY": "1"},
        stdin=subprocess.DEVNULL,
        stdout=output,
        stderr=subprocess.STDOUT,
        start_new_session=True,
    )
print(worker.pid)
LAUNCH
    ) || { echo "Could not start the USB-C worker."; return 1; }
    for ((i=0;i<100;i++)); do
        current=$("$stage/fb1cfg" show 2>/dev/null || true)
        if [[ $current == "online 1 "*"  ${target}.000 Hz "* ]] &&
           grep -q '^ARZOPA desktop requested' "$log"; then
            return 0
        fi
        kill -0 "$child" 2>/dev/null || break
        sleep 0.2
    done
    kill -TERM "$child" 2>/dev/null || true
    for ((i=0;i<60;i++)); do
        kill -0 "$child" 2>/dev/null || break
        sleep 0.1
    done
    tail -10 "$log"
    return 1
}
start_mode "$rate" && exit 0
if [[ $previous ]] && start_mode "$previous"; then
    echo "The switch failed. Restored ${previous} Hz."
else
    echo "The switch failed. The AOC remains the primary display."
fi
exit 1
