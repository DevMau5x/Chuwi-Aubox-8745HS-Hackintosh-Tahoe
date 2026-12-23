#!/bin/bash
# Bring up the ARZOPA on OTG1 after a USB-C-only firmware boot.
set -euo pipefail
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
here=$(cd "$(dirname "$0")" && pwd)
runtime='/Library/Application Support/AuBox Displays'

graphics_ready() {
    local frames
    [[ ! -e /Users/Shared/gpu/phxboot-off ]] || return 1
    [[ $(sysctl -n debug.phxfb_hold 2>/dev/null) == 0 ]] || return 1
    [[ $(sysctl -n debug.phxagdc 2>/dev/null) == 1 ]] || return 1
    frames=$(sysctl -n debug.nvaccel_iop_ok 2>/dev/null) || return 1
    [[ $frames =~ ^[0-9]+$ ]] && (( frames >= 8 )) || return 1
    printf '%s\n' "$frames"
}

if [[ $# -eq 1 && $1 == --frame-count ]]; then
    graphics_ready
    exit $?
fi
phxctl=/Users/Shared/gpu/phxctl/phxctl
tool="$runtime/dmubboot"
work=$(mktemp -d /private/tmp/aubox-handoff.XXXXXX)
mutated=0
encoder_touched=0
firmware_notified=0
link_retraining=0
firmware_rate=14
desktop_online=0
lock_held=0
lock=/private/var/run/aubox-usbc-menu.lock

reg() {
    local value
    value=$("$phxctl" regs "0x${1#0x}" | awk 'NF == 2 && $2 ~ /^0x[0-9a-fA-F]+$/ {print $2}')
    [[ $value =~ ^0x[0-9a-fA-F]{8}$ ]] || return 1
    printf '%s\n' "$value"
}

write_reg() {
    local result
    result=$("$phxctl" wreg "0x${1#0x}" "$2")
    [[ $result == *'kr 0x00000000'* ]] || { printf '%s\n' "$result" >&2; return 1; }
}

wait_stream() {
    local wanted=$1 value i
    for ((i=0; i<20; ++i)); do
        value=$(reg 58cc) || return 1
        if (( (value & 0x10000) == wanted )); then return 0; fi
        sleep 0.02
    done
    return 1
}

restore_pacing() {
    if [[ ${pacing_changed:-0} == 1 ]]; then
        /usr/sbin/sysctl -w debug.nvaccel_iop_vsync=1 || echo "Could not restore frame pacing"
        pacing_changed=0
    fi
}
cleanup() {
    local rc=$? address value failed=0
    trap - EXIT INT TERM
    restore_pacing
    if (( mutated )); then
        if (( desktop_online )); then "$runtime/fb1cfg" offline || failed=1; fi
        if (( encoder_touched )); then
            write_reg 58cc "$blank" || failed=1
            wait_stream 0 || failed=1
        fi
        if (( link_retraining )); then
            "$tool" dptrain 4 "0x${firmware_rate}" || failed=1
            if ! [[ $("$tool" aux rd 0x100 2) =~ ^${firmware_rate}[[:space:]]84[[:space:]]*$ ]]; then
                echo "Could not verify the restored firmware link rate." >&2
                failed=1
            fi
        fi
        while read -r address value; do
            write_reg "$address" "$value" || failed=1
        done < "$work/$([[ $encoder_touched == 1 ]] && echo restore || echo pattern-restore)"
        if (( firmware_notified )); then write_reg 36b8 0x10080001 || failed=1; fi
        if (( encoder_touched )); then write_reg 58cc "$original_stream" || failed=1; fi
        if wait_stream 65536 && (( !failed )); then
            echo "Firmware USB-C stream restored."
        else
            echo "Could not verify restoration. Restart with DisplayPort connected if needed." >&2
            rc=1
        fi
    fi
    if (( lock_held )); then rmdir "$lock" || true; fi
    rm -rf "$work"
    exit "$rc"
}
trap cleanup EXIT
trap 'exit 130' INT
stop_for_shutdown() {
    # launchd is terminating the service. macOS/firmware owns teardown;
    # notifying WindowServer or retraining AUX here can stall shutdown.
    trap - EXIT INT TERM
    if (( lock_held )); then rmdir "$lock" || true; fi
    rm -rf "$work"
    echo "USB-C service stopped without changing the displayed mode."
    exit 0
}
trap stop_for_shutdown TERM

dry_run=0
case "${1:-}" in
    --dry-run) dry_run=1 ;;
    --wake-hbr) [[ $EUID -eq 0 ]] || exit 2; firmware_rate=0a ;;
    --startup) [[ $EUID -eq 0 ]] ;;
    *) exit 2 ;;
esac
[[ $# -eq 1 ]]
initialize_dal=1
train_hbr=1
raise_display_clocks=1
desktop=1
link_rate=20
if (( train_hbr )); then link_rate=10; fi
/usr/bin/python3 "$here/make-pattern-plans.py" "$runtime/plans" "$runtime/arzopa-edid.log" "$work" 144 4 "$link_rate"
[[ $(cat "$work/mode.txt") == '1920 1080 340200 2100 2008 2052 1125 1084 1089 3' ]]

# Keep the USB-C PHY, lane training, link rate and OTG0 intact. Preserve
# write order for the pattern pipe and DP encoder, excluding stream start.
awk '$1 == "w" {
    if ($2 !~ /^58/ && $2 !~ /^590[c-f]$/) print $2, "0x" $3, $4
}' "$work/dp_pre.txt" > "$work/pattern"
awk '$1 == "w" && ($4 ~ /^DIG3_DIG_(BE_CNTL|FE_CNTL|FIFO_CTRL0)$/ ||
                   $4 ~ /^DP3_DP_(PIXEL_FORMAT|MSA_|VID_(TIMING|N$|M$)|STEER_FIFO|SEC_CNTL)/) {
    print $2, "0x" $3, $4
}' "$work/dp_pre.txt" "$work/dp_post.txt" > "$work/encoder"

if (( desktop )); then
    cat "$work/dp_plane.txt" "$runtime/plans/plan_fmt8.txt" > "$work/plane-plan"
fi
if (( dry_run )); then
    cat "$work/mode.txt" "$work/pattern" "$work/encoder"
    if (( desktop )); then cat "$work/plane-plan"; fi
    exit 0
fi
mkdir "$lock"
lock_held=1
exec >>/var/log/aubox-usbc-primary.log 2>&1
echo "== $(date '+%F %T') USB-C-only 144 Hz startup"
[[ $(/usr/bin/python3 "$here/display-topology.py") == usb-c-primary ]]
graphics_ready >/dev/null
[[ $("$tool" aux rd 0x100 2) =~ ^${firmware_rate}[[:space:]]84[[:space:]]*$ ]]
# The firmware's active AUX path did not reliably return EDID over I2C.
# This machine is configured for the ARZOPA on the tested USB-C port.
echo "Verified incoming rate $firmware_rate for $1"
echo "Using the saved ARZOPA EDID on the configured USB-C port."
dmub=$(reg 36a3)
if (( (dmub & 3) != 3 )); then
    if (( !initialize_dal )); then
        printf 'The known 144 Hz sequence requires initialized DAL firmware (scratch0 is %s).\n' "$dmub" >&2
        exit 1
    fi
    firmware=/Users/Shared/gpu/fw/dcn_3_1_4_dmcub.bin
    vbios="$runtime/vbios.bin"
    [[ $(shasum -a 256 "$firmware" | awk '{print $1}') == 454d3eb73045d0a46f9014c42c76df9e65ae9e5da45b8c331584443fe49a8516 ]]
    [[ $(shasum -a 256 "$vbios" | awk '{print $1}') == 69d9222a706a232480a5d6d7a629627c5b2f54629767aebc0ef8e916c6e25223 ]]
    echo "Initializing the same DAL display firmware used by the dual-display runtime."
    upload=$("$phxctl" loadfw "$firmware" 256 350368 51 0x900000)
    printf '%s\n' "$upload"
    [[ $upload == *'kr 0x00000000  status 0x00000000'* ]]
    "$tool" start "$vbios"
    dmub=$(reg 36a3)
    (( (dmub & 3) == 3 ))
    [[ $(/usr/bin/python3 "$here/display-topology.py") == usb-c-primary ]]
    [[ $("$tool" aux rd 0x100 2) =~ ^${firmware_rate}[[:space:]]84[[:space:]]*$ ]]
fi

original_stream=$(reg 58cc)
(( (original_stream & 0x10001) == 0x10001 ))
original_stream=$(printf '0x%x' "$((original_stream & ~0x10000))")
blank=$(printf '0x%x' "$((original_stream & ~1))")
if (( train_hbr )); then
    # This is the union of the link registers written by dmubboot dptrain.
    for address in 58cb 58de 58d8 58c8 58d7 58dd 58cf 58d3; do
        printf '%s\n' "$address"
    done > "$work/link-registers"
else
    touch "$work/link-registers"
fi
if (( desktop )); then
    [[ $("$runtime/fb1cfg" show) == "online 0 "* ]]
    [[ $(ioreg -rc PhxAMDFB -d1 | awk '/PhxFBVramOffset/ {print $NF}') == 100663296 ]]
    clock_mask=$(reg 176)
    awk '$1 == "w" {print $2}' "$work/plane-plan" > "$work/plane-registers"
else
    touch "$work/plane-registers"
fi
awk '!seen[$1]++ {print $1}' "$work/pattern" "$work/encoder" "$work/link-registers" "$work/plane-registers" |
    while read -r address; do printf '%s %s\n' "$address" "$(reg "$address")" || exit 1; done > "$work/snapshot"
awk 'NF != 2 {bad=1} END {exit bad}' "$work/snapshot"
tail -r "$work/snapshot" > "$work/restore"
awk 'NR == FNR {pipe[$1]=1; next} $1 in pipe' "$work/pattern" "$work/restore" > "$work/pattern-restore"

measure_refresh() {
    frames=$(/usr/bin/python3 -I - "$phxctl" <<'ENDPY'
import time,subprocess,sys,re
def sample():
    start=time.monotonic()
    raw=subprocess.check_output([sys.argv[1],'regs','0x508c'],timeout=3,text=True)
    end=time.monotonic()
    m=re.search(r'(?im)^0x0*508c:\s+(0x[0-9a-f]+)\s*$',raw)
    if not m or end-start>.15: raise ValueError('uncertain counter read')
    return int(m[1],16),(start+end)/2
def rate(a,b):
    ticks=(b[0]-a[0])&0xffffff
    elapsed=b[1]-a[1]
    if not 1.9<=elapsed<=6: raise ValueError('sample timing')
    print('OTG1 advanced %d frames in %.3f seconds (%.2f Hz)'%(ticks,elapsed,ticks/elapsed),file=sys.stderr)
    return round(2*ticks/elapsed)
for attempt in range(3):
    try:
        a=sample()
        time.sleep(2)
        frames=rate(a,sample())
        if 275<=frames<=304 or attempt==2:
            print(frames)
            break
    except (ValueError,subprocess.SubprocessError) as err:
        print(err,file=sys.stderr)
else: sys.exit(1)
ENDPY
    ) || return 1
}

check_refresh() {
    measure_refresh || return 1
    (( frames >= 275 && frames <= 304 ))
}

wait_display_smu() {
    local reply i
    for ((i=0; i<80; ++i)); do
        reply=$(reg 1629b) || return 1
        if (( reply != 0 )); then printf '%s\n' "$reply"; return 0; fi
        sleep 0.02
    done
    return 1
}

set_display_clock() {
    local response actual
    response=$(wait_display_smu) || return 1
    (( response == 1 )) || return 1
    write_reg 1629b 0x0 || return 1
    write_reg 16293 0x248 || return 1   # 584 MHz, known working clock plan
    write_reg 16283 "$1" || return 1
    response=$(wait_display_smu) || return 1
    actual=$(reg 16293) || return 1
    printf 'Display SMU message %s response %s, returned %d MHz.\n' "$1" "$response" "$actual"
    (( response == 1 && actual >= 350 && actual <= 1200 ))
}

if (( raise_display_clocks )); then
    # Match the verified working clock plan through the separate display
    # SMU mailbox. Firmware will select its defaults on the next reboot.
    printf 'DENTIST divider before raising clocks: %s\n' "$(reg 124)"
    set_display_clock 0x4
    set_display_clock 0x6
    printf 'DENTIST divider after raising clocks: %s\n' "$(reg 124)"
fi

mutated=1
while read -r address value name; do write_reg "$address" "$value"; done < "$work/pattern"
write_reg 124 "$(reg 124)"
firmware_notified=1
write_reg 36b8 0x10080003
if (( !train_hbr )) && ! check_refresh; then
    # Calibrate only on the disconnected spare pipe, for the observed
    # 58–60 Hz failure. Leave the live firmware desktop on OTG0.
    (( frames >= 112 && frames <= 122 ))
    modulo=$((598874000 * frames / 288))
    printf 'Testing DTO reference divisor %d before routing the encoder.\n' "$modulo"
    pixel_rate=$(reg 144)
    disabled_rate=$(printf '0x%x' "$((pixel_rate & ~0x90))")
    write_reg 144 "$disabled_rate"
    write_reg 146 "$(printf '0x%x' "$modulo")"
    write_reg 144 "$(printf '0x%x' "$((pixel_rate & ~0x80))")"
    check_refresh
fi
encoder_touched=1
write_reg 58cc "$blank"
wait_stream 0
if (( train_hbr )); then
    # Training changes the transmitter itself, so cleanup must retrain the incoming rate
    # before replaying the firmware register snapshot, even after an error.
    link_retraining=1
    write_reg 5871 0x30000800
    "$tool" dptrain 4 0x0a
    [[ $("$tool" aux rd 0x100 2) =~ ^0a[[:space:]]84[[:space:]]*$ ]]
fi
while read -r address value name; do write_reg "$address" "$value"; done < "$work/encoder"
if (( desktop )); then
    # Keep the encoder blank while replacing the pattern with desktop scanout.
    while read -r op address value rest; do
        case "$op" in
            w)
                if [[ $address == 176 ]]; then value=$(printf '%x' "$((clock_mask | 0x10))"); fi
                write_reg "$address" "0x$value"
                ;;
            s) sleep "$(awk -v ms="$address" 'BEGIN {print ms / 1000}')" ;;
            ""|\#*) ;;
            *) echo "Unsupported plane-plan instruction: $op" >&2; exit 1 ;;
        esac
    done < "$work/plane-plan"
    read -r -a mode < "$work/mode.txt"
    desktop_online=1
    "$runtime/fb1cfg" online "$work/edid.bin" mode "${mode[@]}"
    [[ $("$runtime/fb1cfg" show) == "online 1 "* ]]
    write_reg 58cc 0x100001
    wait_stream 65536
    check_refresh
    echo "The USB-C-only 1080p144 desktop framebuffer is online."
    if [[ $("$runtime/fb1cfg" show 2>/dev/null || true) == "online 1 "*"144.000 Hz"* ]] &&
       [[ $(/usr/sbin/sysctl -n debug.nvaccel_iop_vsync 2>/dev/null || true) == 1 ]] &&
       /usr/sbin/sysctl -w debug.nvaccel_iop_vsync=0; then
        pacing_changed=1
    fi
    misses=0

    wake_log=/var/log/phxwake.log
    wake_size=$(stat -f %z "$wake_log" || echo 0)
    while (( misses < 3 )); do
        size=$(stat -f %z "$wake_log" || echo 0)
        if (( size > wake_size )); then
            changes=$(tail -c "+$((wake_size+1))" "$wake_log" 2>/dev/null || true)
            if [[ $changes == *'phxwaked: system has powered on'* ]]; then
                misses=0
                echo "== $(date) USB-C system wake detected"
                # Never replay a previous boot's register snapshot after S4.
                mutated=0
                for ((i=0;i<30;i++)); do
                    changes=$(tail -c "+$((wake_size+1))" "$wake_log" 2>/dev/null || true)
                    [[ $changes == *'done in '*'GRBM_STATUS'* || $changes == *'GPU still up'* ]] && break
                    sleep 1
                done
                wake_size=$(stat -f %z "$wake_log" || echo 0)
                if (( i == 30 )); then
                    echo "GPU recovery timeout"
                    continue
                fi
                for ((i=0;i<20;i++)); do
                    route=$(/usr/bin/python3 "$here/display-topology.py" 2>/dev/null || echo unknown)
                    link=$("$tool" aux rd 0x100 2 2>/dev/null || true)
                    state=$("$runtime/fb1cfg" show 2>/dev/null || true)
                    echo "Wake probe $i route=$route link=$link state=$state"
                    wake_arg=--startup
                    if [[ $link =~ ^0a[[:space:]]84[[:space:]]*$ ]]; then wake_arg=--wake-hbr; fi
                    if [[ $route == usb-c-primary && $link =~ ^(14|0a)[[:space:]]84[[:space:]]*$ &&
                        ( $state == "online 1 "* || $state == "online 0 "* ) ]] && graphics_ready >/dev/null; then
                        if [[ $state == "online 1 "* ]]; then
                            "$runtime/fb1cfg" offline || break
                        fi
                        [[ $("$runtime/fb1cfg" show) == "online 0 "* ]] || break
                        echo "Restarting USB-C from firmware after S4"
                        restore_pacing
                        trap - EXIT INT TERM
                        rmdir "$lock" || exit 1
                        rm -rf "$work"
                        exec /bin/bash "$here/usb-c-primary.sh" "$wake_arg"
                    fi
                    sleep 1
                done
                echo "No verified firmware handoff, skipping modeset"
                continue
            fi
        fi
        wake_size=$size

        sleep 1
        sense=$(reg 53ec) || continue
        if (( sense & 0x02 )); then misses=0; else (( misses += 1 )); fi
    done
else
    write_reg 58cc 0x100001
    wait_stream 65536
    check_refresh
    echo "144 Hz test pattern active for 12 seconds. Read the monitor OSD."
    sleep 12
fi
