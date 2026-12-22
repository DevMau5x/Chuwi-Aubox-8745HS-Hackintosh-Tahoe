#!/bin/bash
set -eu
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
export LC_ALL=C

event_time() {
    sysctl -n kern.boottime kern.waketime | awk '$4 > latest {latest = $4 + 0} END {print latest}'
}

connected() {
    ipconfig getsummary "$device" | awk '
        /LinkStatusActive : TRUE/ {active=1}
        /Addresses :/ {addresses=1}
        END {exit !(active && addresses)}
    ' || return 1
    ipconfig getifaddr "$device" | awk '/^[0-9]+\./ && !/^169\.254\./ {valid=1} END {exit !valid}'
}

event=$(event_time)
age=$(( $(date +%s) - event ))
marker=/private/var/run/aubox-wifi.checked
if [[ ${1:-} != --check ]]; then
    (( age >= 15 && age <= 180 )) || exit 0
    if [[ -f $marker && $(cat "$marker") == "$event" ]]; then exit 0; fi
fi
device=$(networksetup -listallhardwareports | awk '/^Hardware Port: Wi-Fi$/ {getline; print $2}')
[[ $device =~ ^en[0-9]+$ ]] || exit 0
if [[ ${1:-} == --check ]]; then
    connected && echo "$device connected" || echo "$device unavailable"
    exit 0
fi
[[ $EUID == 0 ]] || exit 1
for attempt in 1 2 3; do
    [[ $(event_time) == "$event" ]] || exit 0
    if connected || [[ $(networksetup -getairportpower "$device") != *": On" ]]; then
        echo "$event" > "$marker"
        exit 0
    fi
    if (( attempt < 3 )); then sleep 5; fi
done
networksetup -getinfo Wi-Fi | grep -q "^DHCP Configuration" || exit 0
# After S4 a disconnected adapter can still advertise its old DHCP address.
# Preserve static, IPv6-only and connected networks. Never probe the Internet.
snapshot=$(ifconfig "$device") || exit 0
if ! grep -Eq 'status: inactive[[:space:]]*$' <<< "$snapshot" &&
   awk '/inet6 [23]/ || ($1 == "inet" && $2 !~ /^169\.254\./) {valid=1} END {exit !valid}' <<< "$snapshot"; then exit 0; fi
[[ $(event_time) == "$event" ]] || exit 0
[[ $(networksetup -getairportpower "$device") == *": On" ]] || exit 0
if connected; then exit 0; fi
echo "$event" > "$marker"
logger -t aubox-wifi "Retrying Wi-Fi auto-join on $device after boot or wake"
restore() { networksetup -setairportpower "$device" on; }
trap restore EXIT
trap 'exit 1' INT TERM HUP
networksetup -setairportpower "$device" off
sleep 2
restore
trap - EXIT
sleep 20
if connected; then
    logger -t aubox-wifi "Wi-Fi recovered on $device"
else
    logger -t aubox-wifi "Wi-Fi still unavailable on $device after one retry"
fi
