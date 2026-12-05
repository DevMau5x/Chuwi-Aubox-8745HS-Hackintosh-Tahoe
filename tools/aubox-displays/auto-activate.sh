#!/bin/bash
# Keep the already-tested DP-primary + USB-C-secondary path available.
set -u
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
cd "$(dirname "$0")" || exit 1
phxctl=/Users/Shared/gpu/phxctl/phxctl
r() { "$phxctl" regs "$1" | awk 'NF == 2 {print $2}'; }
attempted=0
while :; do
    sleep 3
    state=$(./fb1cfg show 2>/dev/null) || continue
    hpd=$(r 0x53ec) || continue
    [[ $hpd =~ ^0x[0-9a-fA-F]+$ ]] || continue
    if (( (hpd & 0x10) == 0 )); then
        attempted=0
        continue
    fi
    [[ $state == "online 0 "* && $attempted == 0 ]] || continue
    dp=$(r 0x5672) || continue
    usb=$(r 0x5872) || continue
    [[ $dp =~ ^0x[0-9a-fA-F]+$ && $usb =~ ^0x[0-9a-fA-F]+$ ]] || continue
    if (( (dp & 1) == 0 && (usb & 1) != 0 )); then
        ./usb-c-primary.sh --check-ready >/dev/null 2>&1 || continue
        attempted=1
        ./usb-c-primary.sh --startup || echo 'USB-C-only automatic activation exited. See /var/log/aubox-usbc-primary.log.'
        continue
    fi
    (( (dp & 1) != 0 && (usb & 1) == 0 )) || continue
    ./desktop-usbc.sh --check-ready >/dev/null 2>&1 || continue
    # Match the validated EDID vendor/product before using the stored timings.
    identity=
    for delay in 1 2 3; do
        [[ ! -d /private/var/run/aubox-usbc-menu.lock ]] || break
        identity=$(./aux-probe 2>&1) || { sleep "$delay"; continue; }
        break
    done
    [[ ! -d /private/var/run/aubox-usbc-menu.lock ]] || continue
    attempted=1
    if ! printf '%s\n' "$identity" | grep -q '^00 ff ff ff ff ff ff 00 1e e4 61 11 '; then
        echo 'USB-C automatic activation skipped: ARZOPA EDID could not be verified.'
        continue
    fi
    ./menu-switch.sh 144 || ./menu-switch.sh 60 || echo 'USB-C automatic activation failed. Reconnect to retry.'
done
