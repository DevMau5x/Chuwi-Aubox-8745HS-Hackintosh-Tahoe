#!/bin/bash
# Route the second macOS framebuffer to the ARZOPA until interrupted.
set -euo pipefail

[[ $EUID -eq 0 ]] || { echo "Run the desktop trial with sudo." >&2; exit 1; }
# phxfb-boot is consumed by the primary framebuffer and rearmed by PhxBoot
# only after WindowServer has passed the graphics startup checks.
if [[ -e /Users/Shared/gpu/phxboot-off || -e /var/db/phxboot.pending ]] ||
   ! /usr/sbin/nvram phxfb-boot >/dev/null 2>&1; then
    echo "Graphics startup has not finished. Wait for PhxBoot to finish before enabling USB-C." >&2
    exit 1
fi
if [[ ${1:-} == --check-ready && $# -eq 1 ]]; then exit 0; fi
[[ $# -eq 1 && ( $1 == 60 || $1 == 144 ) ]] || { echo "Usage: $0 60|144" >&2; exit 2; }
refresh=$1
lanes=2
if [[ $refresh == 144 ]]; then lanes=4; fi

stage=$(cd "$(dirname "$0")" && pwd)
if [[ -d "$stage/plans" ]]; then
    source="$stage/plans"
    vbios="$stage/vbios.bin"
else
    source_path=$(/usr/bin/find /Users/k/hackintosh-work/mechrevo -name plan_dp_pre.txt -print -quit)
    source=$(dirname "$source_path")
    vbios=/Users/k/Desktop/hackintosh-dump/vbios.bin
fi
tool="$stage/dmubboot"
phxctl=/Users/Shared/gpu/phxctl/phxctl
r() { "$phxctl" regs "$1" | /usr/bin/awk 'NF == 2 {print $2}'; }
w() {
    local output
    output=$("$phxctl" wreg "$1" "$2")
    if [[ $output != *'kr 0x00000000'* ]]; then
        printf '%s\n' "$output" >&2
        return 1
    fi
}

dmub=$(r 0x36a3); primary=$(r 0x5672); secondary=$(r 0x5872)
otg0=$(r 0x5001); otg1=$(r 0x5081); hpd=$(r 0x53ec)
if [[ ! $dmub || ! $primary || ! $secondary || ! $otg0 || ! $otg1 || ! $hpd ]] ||
   (( !(primary & 1) || (secondary & 1) || !(otg0 & 1) || (otg1 & 1) || !(hpd & 0x10) )); then
    echo "Expected the primary AOC and connected ARZOPA on idle display pipe 1." >&2
    exit 1
fi

# Validate the experimental framebuffer before touching the display block.
current=$("$stage/fb1cfg" show)
[[ $current == "online 0 "* ]] || { echo "The experimental framebuffer is already online." >&2; exit 1; }
offset=$(/usr/sbin/ioreg -rc PhxAMDFB -d1 | /usr/bin/awk '/PhxFBVramOffset/ {print $NF}')
[[ $offset == 100663296 ]] || { echo "Unexpected second framebuffer VRAM offset: $offset" >&2; exit 1; }

if (( dmub != 3 )); then
    upload=$("$phxctl" loadfw /Users/Shared/gpu/fw/dcn_3_1_4_dmcub.bin 256 350368 51 0x900000)
    printf '%s\n' "$upload"
    [[ $upload == *'kr 0x00000000  status 0x00000000'* ]]
    "$tool" start "$vbios"
fi

plans=$(/usr/bin/mktemp -d /private/tmp/aubox-usbc-plan.XXXXXX)
pipe_changed=0
desktop_online=0
stop_request="/private/var/run/aubox-usbc-stop.$$"
clock_mask=$(r 0x176)
[[ $clock_mask ]]
cleanup() {
    if [[ $desktop_online == 1 ]]; then
        "$stage/fb1cfg" offline || true
    fi
    if [[ $pipe_changed == 1 ]]; then
        "$tool" run "$plans/plan_dp_off1.txt" >/dev/null || true
        "$tool" dpoff >/dev/null || true
        "$tool" run "$plans/plan_dp_off2.txt" >/dev/null || true
        w 0x176 "$clock_mask" || true
        w 0x36b8 0x10080001 || true
    fi
    /bin/rm -f "$stop_request"
    /bin/rm -rf "$plans"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
/usr/bin/python3 "$stage/make-pattern-plans.py" "$source" "$stage/arzopa-edid.log" "$plans" "$refresh" "$lanes" 10
read -r -a mode < "$plans/mode.txt"
# Preserve the other pipes' DPP clock bits while enabling pipe 1's.
pipe1_clock=$(printf '%x' "$((clock_mask | 0x10))")
/usr/bin/sed "s/^w 176 10 /w 176 $pipe1_clock /" "$plans/dp_plane.txt" > "$plans/plane-with-shared-clock.txt"
# Publish only after the hardware is carrying a stream.
cat "$plans/mode.txt"

pipe_changed=1
"$tool" run "$plans/dp_pre.txt" >/dev/null
"$tool" dptrain "$lanes" 0x0a | /usr/bin/awk '/LINK UP|training failed|^link / { print; fflush() }'
[[ $(r 0x58cb) == "$(printf '0x%08x' "$((lanes - 1))")" ]]
[[ $(r 0x58c8) == 0x00000010 ]]
trained=$("$tool" aux rd 0x100 2)
printf '%s
' "$trained"
if ! printf '%s
' "$trained" | /usr/bin/grep -Eq "^0a 8${lanes} "; then
    echo "The trained link does not match the requested HBR lane count." >&2
    exit 1
fi
"$tool" run "$plans/dp_post.txt" >/dev/null
"$tool" run "$plans/plane-with-shared-clock.txt" >/dev/null
"$tool" run "$source/plan_fmt8.txt" >/dev/null
w 0x124 "$(r 0x124)"
w 0x36b8 0x10080003
# The first mode announcement triggers the second display's connect interrupt.
desktop_online=1
"$stage/fb1cfg" online "$plans/edid.bin" mode "${mode[@]}"
echo "ARZOPA desktop requested at ${refresh} Hz. Press Return here to turn it off."
"$phxctl" regs 0x5001 0x5081 0x508c 0x5872 0x58c8 0x58cc
if [[ ${AUBOX_MENU_STAY:-0} == 1 ]]; then
    while [[ ! -f $stop_request ]]; do
        /bin/sleep 1
        sense=$(r 0x53ec) || continue
        if [[ $sense =~ ^0x[0-9a-fA-F]+$ ]] && (( (sense & 0x10) == 0 )); then
            /bin/sleep 1
            sense=$(r 0x53ec) || continue
            if [[ $sense =~ ^0x[0-9a-fA-F]+$ ]] && (( (sense & 0x10) == 0 )); then break; fi
        fi
    done
else
    read -r _ || true
fi
