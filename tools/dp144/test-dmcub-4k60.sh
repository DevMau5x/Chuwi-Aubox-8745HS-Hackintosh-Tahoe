#!/bin/bash
# AuBox firmware-only trial. The default checks the live display without changing its mode.
set -euo pipefail
umask 077

case ${1:---check} in
    --check) run=0 ;;
    --run) run=1 ;;
    *) printf 'Usage: sudo bash %s [--check | --run]\n' "${0##*/}" >&2; exit 2 ;;
esac
[[ $# -le 1 && $EUID -eq 0 ]] || { printf 'Run with sudo.\n' >&2; exit 2; }

stage=$(cd "$(dirname "$0")" && pwd)
gpu=/Users/Shared/gpu
phxctl=$gpu/phxctl/phxctl
fw=$gpu/fw/dcn_3_1_4_dmcub.bin
display_tools='/Library/Application Support/AuBox Displays'
dmub=$display_tools/dmubboot
probe=$stage/phxaccel-test/probe-primary-dp

die() { printf '%s\n' "$*" >&2; exit 1; }
r() {
    local value
    value=$("$phxctl" regs "$1" | /usr/bin/awk 'NF == 2 {print $2}')
    [[ $value =~ ^0x[[:xdigit:]]{8}$ ]] || die "Could not read register $1."
    printf '%s\n' "$value"
}
mode() {
    local reg value
    for reg in 0x4fea 0x4fef 0x4f8b 0x5001 0x5672 0x56c8 0x56cc 0x64c0 0x65d4; do
        value=$(r "$reg") || return 1
        printf '%s %s\n' "$reg" "$value"
    done
}
frames_advance() {
    local before after frames
    before=$(r 0x500c)
    /bin/sleep 2
    after=$(r 0x500c)
    frames=$(( (after - before) & 0x00ffffff ))
    (( frames >= 105 && frames <= 155 )) || die "OTG0 advanced $frames frames in the 60 Hz check."
    printf 'OTG0 advanced %u frames.\n' "$frames"
}

[[ -x $phxctl && -x $dmub && -x $probe && -r $fw && -r $gpu/vbios.bin ]] || die 'A local display tool or firmware file is missing.'
[[ $(/usr/bin/stat -f %z "$fw") == 350624 ]] || die 'DMCUB firmware does not match the known loader layout.'
fw_hash=$(/usr/bin/shasum -a 256 "$fw" | /usr/bin/awk '{print $1}')
[[ $fw_hash == 454d3eb73045d0a46f9014c42c76df9e65ae9e5da45b8c331584443fe49a8516 ]] || die 'DMCUB firmware does not match the installed reference image.'
vbios_hash=$(/usr/bin/shasum -a 256 "$gpu/vbios.bin" | /usr/bin/awk '{print $1}')
[[ $vbios_hash == 69d9222a706a232480a5d6d7a629627c5b2f54629767aebc0ef8e916c6e25223 ]] || die 'The active VBIOS differs from the reference used to derive the DP route.'
[[ ! -e $gpu/phxboot-off && ! -e /var/db/phxboot.pending ]] || die 'The graphics startup checks have not finished.'
"$display_tools/desktop-usbc.sh" --check-ready || die 'PhxBoot has not armed the next boot.'
[[ $("$display_tools/fb1cfg" show) == 'online 0 '* ]] || die 'Disconnect the secondary display for this trial.'
dig1=$(r 0x5672); dig3=$(r 0x5872); hpd1=$(r 0x53dc); hpd3=$(r 0x53ec)
(( (dig1 & 1) && !(dig3 & 1) && (hpd1 & 2) && !(hpd3 & 2) )) || die 'Expected a single monitor on full-size DisplayPort.'
[[ $(r 0x4fea) == 0x00000f9f && $(r 0x4fef) == 0x000008ad ]] || die 'The OTG totals do not match the saved 4K60 baseline.'
before=$(mode)
printf '%s\n' "$before"
frames_advance
"$probe"
scratch=$(r 0x36a3)
printf 'DMCUB boot status before trial: %s\n' "$scratch"
if (( !run )); then
    printf 'Preflight passed. No firmware upload was attempted.\n'
    exit 0
fi

lock=/private/var/run/aubox-usbc-menu.lock
/bin/mkdir "$lock" || die 'Another display operation is active.'
inhibit=
cleanup() {
    [[ -z $inhibit ]] || kill "$inhibit" 2>/dev/null || true
    /bin/rmdir "$lock" 2>/dev/null || true
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
/usr/bin/caffeinate -i -s -w $$ &
inhibit=$!

log=$(/usr/bin/mktemp "$stage/dmcub-4k60.XXXXXX")
/bin/chmod 644 "$log"
exec > >(/usr/bin/tee "$log") 2>&1
printf 'Firmware trial log: %s\n' "$log"
printf '%s\n' "$before"
if (( (scratch & 3) != 3 )); then
    # This is the same upload and inbox layout used by the installed secondary-display tool.
    upload=$("$phxctl" loadfw "$fw" 256 350368 51 0x900000)
    printf '%s\n' "$upload"
    [[ $upload == *'kr 0x00000000  status 0x00000000'* ]] || die 'The PSP rejected the display firmware.'
    "$dmub" start "$gpu/vbios.bin" || die 'DMCUB failed to start. Reboot to restore the firmware display if needed.'
fi
scratch=$(r 0x36a3)
(( (scratch & 3) == 3 )) || die 'The driver-mode firmware and mailbox are not ready.'
[[ $(r 0x3694) == 0x64000000 && $(r 0x3695) == 0x00002000 &&
   $(r 0x367d) == 0x02810000 && $(r 0x367e) == 0x00000080 &&
   $(r 0x3696) == "$(r 0x3697)" ]] || die 'The live inbox is not the expected idle inbox of the display tool.'

# QUERY_FEATURE_CAPS, subtype 0, return status bit set, 14 payload bytes.
if ! reply=$("$dmub" cmd 0e010006 0 0 0 0 0 0 0 2>&1); then
    printf '%s\n' "$reply"
    die 'DMCUB query command failed.'
fi
printf '%s\n' "$reply"
header=$(/usr/bin/awk '/reply words:/ {print substr($(NF-1),9,8)}' <<< "$reply")
[[ $header =~ ^[[:xdigit:]]{8}$ ]] || die 'DMCUB did not return a readable capability reply.'
(( (16#$header & 0x100ff) == 6 )) || die 'DMCUB did not acknowledge the capability query.'
[[ $(mode) == "$before" ]] || die 'A scanout register changed during firmware takeover.'
frames_advance
"$probe"
printf 'PASS: DMCUB answered the query and the 4K60 DisplayPort stream is still active.\n'
