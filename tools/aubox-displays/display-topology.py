"""Identify the AuBox boot display routing without changing any registers."""

import re
import subprocess
import sys


REGISTERS = (
    0x5001,  # OTG0 control
    0x5081,  # OTG1 control
    0x53EC,  # USB-C hot-plug status
    0x5672,  # Full-size DisplayPort DIG1 backend enable
    0x5872,  # USB-C DIG3 backend enable
)
PHXCTL = "/Users/Shared/gpu/phxctl/phxctl"


def classify(snapshot):
    otg0, otg1, hpd, dig1, dig3 = (snapshot[reg] for reg in REGISTERS)
    routes = (bool(otg0 & 1), bool(otg1 & 1), bool(hpd & 0x10),
              bool(dig1 & 1), bool(dig3 & 1))
    return {
        (True, False, False, True, False): "displayport-only",
        (True, False, True, False, True): "usb-c-primary",
        (True, False, True, True, False): "dual-usb-c-idle",
        (True, True, True, True, True): "dual-active",
    }.get(routes, "unknown")


def parse_snapshot(output):
    snapshot = {}
    for line in output.splitlines():
        match = re.fullmatch(r"(0x[0-9a-fA-F]+):\s+(0x[0-9a-fA-F]{8})", line)
        if match:
            reg, value = (int(field, 16) for field in match.groups())
            if reg in snapshot:
                raise ValueError(f"duplicate register 0x{reg:x}")
            snapshot[reg] = value
    if set(snapshot) != set(REGISTERS):
        raise ValueError("incomplete register snapshot")
    return snapshot


def main():
    try:
        if sys.argv[1:] == ["--stdin"]:
            output = sys.stdin.read()
        elif len(sys.argv) == 1:
            output = subprocess.check_output(
                [PHXCTL, "regs", *(hex(reg) for reg in REGISTERS)],
                text=True, timeout=5,
            )
        else:
            raise ValueError("usage: display-topology.py [--stdin]")
        topology = classify(parse_snapshot(output))
    except (ValueError, OSError, subprocess.SubprocessError) as error:
        print(error, file=sys.stderr)
        return 2
    print(topology)
    return 1 if topology == "unknown" else 0


if __name__ == "__main__":
    sys.exit(main())
