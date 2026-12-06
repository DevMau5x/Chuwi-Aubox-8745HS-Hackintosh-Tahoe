#!/usr/bin/env python3
"""Generate an OpenCore config with the AuBox USB audio fix for Tahoe 25G342."""

import argparse
import hashlib
from pathlib import Path
import plistlib
import struct
import subprocess


BUILD = "25G342"
DARWIN = "25.6.0"
BOOT_KC = Path("/System/Library/KernelCollections/BootKernelExtensions.kc")
BOOT_KC_HASH = "9bb053cf695957c13ce4b5497490b1f24ab69fea1cdeed57138580a8235ba840"
IDENTIFIER = "com.apple.driver.usb.AppleUSBXHCI"
COMMENT = "AuBox 25G342 test: service the isochronous event ring on the work loop"
PREVIOUS_COMMENT = "AuBox 25G342 test: request isochronous interrupts at USB frame boundaries"

# Unslid addresses from this build of AppleUSBXHCI. Only relative branches
# are emitted, so the resulting code does not depend on the kernel slide.
WORK_LOOP_START = 0xFFFFFF8002F2059F
ISO_FILTER = 0xFFFFFF8002F206B4
IO_ACTION = 0xFFFFFF8002F20DF2
PRIMARY_ACTION = 0xFFFFFF8002F21426
ORIGINAL_ACTION = bytes.fromhex(
    "488b03 4889df 4c89fe 4489f2 ff90c00b0000"
    "488b03 4889df 31f6 4489f2 ff90d00b0000"
    "488b03 488b80e00b0000 4889df 4c89fe 4489f2 4883c408 5b415e415f5d ffe0"
)
ORIGINAL_EHB_CHECK = bytes.fromhex(
    "488bbb500e0000 488b07 ff9068010000 84c0 0f8439030000"
)


def work_loop_code():
    code = bytearray()

    def branch(opcode, target):
        next_instruction = WORK_LOOP_START + len(code) + 5
        code.append(opcode)
        code.extend(struct.pack("<i", target - next_instruction))

    # Process ring 2 using Apple's filter before delivering its completion
    # callbacks. RBX, R15 and R14D hold the controller, source and count.
    code.extend(bytes.fromhex("4889df 4c89fe"))
    branch(0xE8, ISO_FILTER)
    code.extend(bytes.fromhex("488b03 4889df 4c89fe 4489f2 ff90c00b0000"))

    # Keep handling the normal and primary rings in the original order.
    # These entry points are the ones in AppleUSBXHCIPCI's vtable on the AuBox.
    code.extend(bytes.fromhex("4889df 31f6 4489f2"))
    branch(0xE8, IO_ACTION)
    code.extend(bytes.fromhex("4889df 4c89fe 4489f2 4883c408 5b415e415f5d"))
    branch(0xE9, PRIMARY_ACTION)
    if len(code) != len(ORIGINAL_ACTION):
        raise ValueError("The replacement work-loop block has the wrong length")
    return code


def patch_bytes(image):
    if image.count(ORIGINAL_ACTION) != 1 or image.count(ORIGINAL_EHB_CHECK) != 1:
        raise ValueError("Expected one work-loop action and one interrupt-pending branch")

    start = image.index(ORIGINAL_ACTION)
    ehb_check = image.index(ORIGINAL_EHB_CHECK)
    if ehb_check - start != 0x16D:
        raise ValueError("The isochronous filter has an unexpected layout")

    # One OpenCore entry applies both changes together. Preserve all bytes
    # between the blocks, including the driver's power and inactive checks.
    find = image[start:ehb_check + len(ORIGINAL_EHB_CHECK)]
    replacement = bytearray(find)
    replacement[:len(ORIGINAL_ACTION)] = work_loop_code()
    # Ignore the EHB early exit. Apple's ring reader still tests the transfer
    # event cycle bit and uses its existing synchronization and dequeue path.
    replacement[-6:] = bytes.fromhex("660f1f440000")
    return find, bytes(replacement)


def verified_entry():
    build = subprocess.check_output(["/usr/bin/sw_vers", "-buildVersion"], text=True).strip()
    if build != BUILD:
        raise ValueError(f"Expected macOS build {BUILD}, found {build}")
    data = BOOT_KC.read_bytes()
    if hashlib.sha256(data).hexdigest() != BOOT_KC_HASH:
        raise ValueError("The boot kernel collection differs from the verified image")
    find, replacement = patch_bytes(data)

    return {
        "Arch": "x86_64",
        "Base": "",
        "Comment": COMMENT,
        "Count": 1,
        "Enabled": True,
        "Find": find,
        "Identifier": IDENTIFIER,
        "Limit": 0,
        "Mask": b"",
        "MaxKernel": DARWIN,
        "MinKernel": DARWIN,
        "Replace": replacement,
        "ReplaceMask": b"",
        "Skip": 0,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="known working OpenCore config.plist")
    parser.add_argument("output", type=Path, help="new config path (must not already exist)")
    args = parser.parse_args()

    try:
        entry = verified_entry()
        config = plistlib.loads(args.source.read_bytes())
        if config["Misc"]["Security"]["Vault"] != "Optional":
            raise ValueError("The source EFI requires vault regeneration")
        if config["Misc"]["Boot"]["LauncherOption"] != "Disabled":
            raise ValueError("The source EFI can change EFI boot priority")
        patches = config["Kernel"]["Patch"]
        matches = [i for i, patch in enumerate(patches) if patch["Identifier"] == IDENTIFIER]
        if len(matches) > 1:
            raise ValueError("The source config has multiple AppleUSBXHCI patches")
        if matches:
            index = matches[0]
            patch = patches[index]
            if patch != entry and patch["Comment"] != PREVIOUS_COMMENT:
                raise ValueError("The source config already has an unrelated AppleUSBXHCI patch")
            patches[index] = entry
        else:
            patches.append(entry)
        with args.output.open("xb") as file:
            plistlib.dump(config, file, sort_keys=False)
    except (OSError, ValueError, KeyError) as error:
        parser.exit(1, f"{error}\n")
    print(f"Wrote {args.output} for macOS build {BUILD}.")


if __name__ == "__main__":
    main()
