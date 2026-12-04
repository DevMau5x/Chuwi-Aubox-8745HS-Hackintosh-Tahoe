#!/usr/bin/env python3
"""Apply the IO80211FamilyLegacy scan/node bypass to a COPY of the binary.

  python3 -I scripts/patch-io80211-legacy.py <pristine-binary> <output-binary>

Never edits the input. The three byte patterns come from achcyano/AirportRTW89's
tools/patch_io80211legacy.py (read as data, not executed).

Why this is not just that script:

* Patterns 1 and 2 embed RELATIVE CALL OFFSETS (e8 2b010000 -> e8 d31a0000), so they are only
  correct for the exact IO80211FamilyLegacy build the author patched. Each must match exactly
  once, or we refuse -- a wrong-version binary would crash at boot.

* Pattern 3 (0f8553010000, a `jne +0x153`) matches TWICE in the OCLP v1.0.0 binary:
  at 0xae873 and 0xccfec. The author's script uses data.find(), i.e. the FIRST occurrence.
  Locality confirms that is the intended one: 0xae873 is only 258 bytes past pattern 2
  (0xae771), inside the same scan routine, while 0xccfec is ~125 KB away in unrelated code.
  We take the first occurrence AND assert it sits within 4 KiB after pattern 2, so a future
  binary where that no longer holds is refused rather than silently mis-patched.

Run with -I from outside any untrusted directory.
"""

import sys
import os

# (name, find, replace)
PATCHES = [
    ("Scan parameter override",
     "4c89fee82b0100004c89f74c89fee810090000",
     "be01000000e8d31a0000909090909090909090"),
    ("StartScan rsi override & redirect",
     "4889dee8e9f2ffff",
     "6a015ee8a3040000"),
    ("Node bypass conditional jump NOP",
     "0f8553010000",
     "909090909090"),
    # ---- OUR ADDITION, not from the author's script. See docs/WIFI.md. ----
    # The three patches above only affect IO80211ScanManager's node gate (~0xae873). They never
    # run on Tahoe, because the OUTER ioctl wrapper getScanResult() rejects the request first:
    #
    #   78a7c: 81 7b 18 8c 04 00 00   cmpl $0x48c, 0x18(%rbx)   ; req_len must == 1164
    #   78a83: 0f 85 f9 01 00 00      jne  <error>
    #
    # 1164 is sizeof(apple80211_scan_result) in the Ventura-era family: 140-byte header +
    # asr_ie_data[1024]. Tahoe's airportd sends len[2272] - the struct grew - so every
    # APPLE80211_IOC_SCAN_RESULT fails with -1 before the scan filter is consulted. That, not the
    # filter, is why the menu bar stays empty even though the driver holds 25 real BSS nodes.
    #
    # Fix: jne (0f 85) -> jb (0f 82). Same cmp, same displacement, ONE byte. The branch now fires
    # only when req_len < 1164, so undersized buffers are still rejected and Tahoe's 2272 passes.
    # copyIn/copyOut keep their hardcoded 0x48c length, so only the first 1164 bytes of the larger
    # user buffer are touched - no overflow in either direction.
    ("Scan-result size gate: accept Tahoe's larger apple80211_scan_result (jne -> jb)",
     "817b188c0400000f85f9010000",
     "817b188c0400000f82f9010000"),
]

LOCALITY_WINDOW = 4096  # pattern 3 must be within this many bytes AFTER pattern 2


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    src, dst = sys.argv[1], sys.argv[2]

    if not os.path.isfile(src):
        sys.exit(f"input not found: {src}")
    if os.path.exists(dst):
        sys.exit(f"refusing to overwrite existing output: {dst}")
    if os.path.realpath(src) == os.path.realpath(dst):
        sys.exit("input and output must differ")

    data = bytearray(open(src, "rb").read())
    print(f"input: {src} ({len(data)} bytes)")

    offsets = {}
    for name, fhex, rhex in PATCHES:
        find, repl = bytes.fromhex(fhex), bytes.fromhex(rhex)
        if len(find) != len(repl):
            sys.exit(f"{name}: find/replace length mismatch")
        n = data.count(find)
        if name.startswith("Node bypass"):
            if n < 1:
                sys.exit(f"{name}: pattern absent -- wrong binary version, refusing")
            off = data.find(find)  # first occurrence, as the author's script does
            p2 = offsets.get("StartScan rsi override & redirect")
            if p2 is None:
                sys.exit("internal: pattern 2 not located before pattern 3")
            delta = off - p2
            if not (0 <= delta <= LOCALITY_WINDOW):
                sys.exit(f"{name}: first occurrence at 0x{off:x} is {delta:+d} bytes from "
                         f"pattern 2 (0x{p2:x}); expected 0..{LOCALITY_WINDOW}. "
                         f"Locality no longer holds -- refusing rather than mis-patching.")
            print(f"{name}: {n} occurrences, taking the first at 0x{off:x} "
                  f"({delta:+d} bytes from pattern 2) -- locality OK")
        else:
            if n != 1:
                sys.exit(f"{name}: expected exactly 1 match, found {n} -- "
                         f"wrong binary version, refusing")
            off = data.find(find)
            print(f"{name}: unique match at 0x{off:x}")
        offsets[name] = off
        data[off:off + len(find)] = repl

    with open(dst, "wb") as fh:
        fh.write(data)

    # Verify what actually landed on disk.
    back = open(dst, "rb").read()
    if len(back) != len(data):
        sys.exit("verification failed: size changed")
    for name, fhex, rhex in PATCHES:
        off = offsets[name]
        repl = bytes.fromhex(rhex)
        if back[off:off + len(repl)] != repl:
            sys.exit(f"verification failed: {name} not present at 0x{off:x}")
    print(f"output: {dst}")
    print(f"all {len(PATCHES)} patches applied and verified")


if __name__ == "__main__":
    main()