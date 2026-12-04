#!/usr/bin/env python3
"""Migrate an existing Chuwi legacy Wi-Fi EFI to AirPort_RTW89 0.7.1.

Usage: install-francium-wifi.py OC_DIRECTORY RELEASE_ZIP [--check]
"""

import argparse
import filecmp
import hashlib
import plistlib
from pathlib import Path
import shutil
import subprocess
import tempfile


RELEASE_SHA256 = "5fde3f9fb64505669c1baab515fd4ea925752fe93318bd44f40efd08f486cf04"
DRIVER = "AirPort_RTW89.kext"
FRONT = f"{DRIVER}/Contents/PlugIns/AirPortRTW89Front.kext"
STACK = ("IOSkywalkFamily.kext", "IO80211FamilyLegacy.kext", "AMFIPass.kext")
SKYWALK_ID = "com.apple.iokit.IOSkywalkFamily"
APPLE_NVRAM = "7C436110-AB2A-4BBB-A880-FE41995C9F82"
LEGACY_DRIVERS = {"airportrtw.kext", "airportrtw89.kext"}


def read_plist(path):
    with path.open("rb") as file:
        return plistlib.load(file)


def configure(config):
    if config["Misc"]["Security"]["SecureBootModel"] != "Disabled":
        raise ValueError("This legacy Wi-Fi stack requires SecureBootModel=Disabled")

    kernel = config["Kernel"]
    required = ("Lilu.kext", *STACK)
    entries = {}
    for path in required:
        matches = [entry for entry in kernel["Add"] if entry["BundlePath"] == path]
        if len(matches) != 1 or not matches[0]["Enabled"]:
            raise ValueError(f"Expected one enabled {path} entry in the existing legacy stack")
        entries[path] = matches[0]

    blocks = [entry for entry in kernel["Block"] if entry["Identifier"] == SKYWALK_ID]
    if (len(blocks) != 1 or not blocks[0]["Enabled"] or blocks[0]["Strategy"] != "Exclude"
            or blocks[0]["Arch"] not in ("Any", "x86_64")
            or blocks[0]["MinKernel"] not in ("", "23.0.0") or blocks[0]["MaxKernel"]):
        raise ValueError("Expected the existing IOSkywalkFamily Exclude block")

    rest = []
    for entry in kernel["Add"]:
        path = entry["BundlePath"]
        if path in (*STACK, DRIVER, FRONT):
            continue
        if (path.partition("/")[0].lower() in LEGACY_DRIVERS
                or path in {"AirPortRTW89Front.kext",
                            "IO80211FamilyLegacy.kext/Contents/PlugIns/AirPortBrcmNIC.kext"}):
            entry["Enabled"] = False
        rest.append(entry)

    new_entries = [entries[path] for path in STACK]
    for bundle, executable in ((DRIVER, "AirPort_RTW89"), (FRONT, "AirPortRTW89Front")):
        new_entries.append({
            "Arch": "x86_64",
            "BundlePath": bundle,
            "Comment": "FranciumOS AirPort_RTW89 0.7.1",
            "Enabled": True,
            "ExecutablePath": f"Contents/MacOS/{executable}",
            "MaxKernel": "",
            "MinKernel": "23.0.0",
            "PlistPath": "Contents/Info.plist",
        })
    index = rest.index(entries["Lilu.kext"]) + 1
    kernel["Add"] = rest[:index] + new_entries + rest[index:]

    nvram = config["NVRAM"]
    variables = nvram["Add"][APPLE_NVRAM]
    args = variables.get("boot-args", "").split()
    updated = [arg for arg in args if arg.partition("=")[0] != "-rtw89nowpa3"]
    for arg in ("-amfipassbeta", "-owlyeb1off"):
        if arg not in updated:
            updated.append(arg)
    if updated != args:
        variables["boot-args"] = " ".join(updated)
        delete = nvram["Delete"].setdefault(APPLE_NVRAM, [])
        if "boot-args" not in delete:
            delete.append("boot-args")
    return config


def validate_paths(config, kexts, release):
    relevant = {"Lilu.kext", *STACK, DRIVER, FRONT}
    for entry in config["Kernel"]["Add"]:
        path = entry["BundlePath"]
        if path not in relevant:
            continue
        bundle = (release if path in {DRIVER, FRONT} else kexts) / path
        info = read_plist(bundle / entry["PlistPath"])
        executable = entry["ExecutablePath"]
        if (Path(executable).name != info["CFBundleExecutable"]
                or not (bundle / executable).is_file()):
            raise ValueError(f"Missing or mismatched executable for {path}")


def install(oc, archive, check):
    config_path = oc / "config.plist"
    original = config_path.read_bytes()
    config = configure(plistlib.loads(original))
    kexts = oc / "Kexts"
    if hashlib.sha256(archive.read_bytes()).hexdigest() != RELEASE_SHA256:
        raise ValueError("Release ZIP does not match the upstream AirPort_RTW89 0.7.1 SHA-256")

    with tempfile.TemporaryDirectory(prefix="chuwi-wifi-") as directory:
        release = Path(directory)
        subprocess.run(["/usr/bin/unzip", "-q", str(archive), f"{DRIVER}/*", "-d", directory],
                       check=True)
        bundle = release / DRIVER
        # Upstream adds plug-ins and resources after signing the outer bundle.
        subprocess.run(["/usr/bin/codesign", "--force", "--sign", "-", str(bundle)], check=True)
        subprocess.run(["/usr/bin/codesign", "--verify", "--deep", "--strict", str(bundle)],
                       check=True)
        validate_paths(config, kexts, release)

        updated = plistlib.dumps(config, sort_keys=False)
        if check:
            print(f"Validated {config_path} and both x86_64 driver bundles. No EFI files written.")
            return

        destination = kexts / DRIVER
        existing = destination.exists()
        if existing:
            for path in bundle.rglob("*"):
                relative = path.relative_to(bundle)
                if path.is_file() and not filecmp.cmp(path, destination / relative, shallow=False):
                    raise ValueError(f"Existing {DRIVER} differs at {relative}")
            subprocess.run(["/usr/bin/codesign", "--verify", "--deep", "--strict", str(destination)],
                           check=True)
        if plistlib.loads(original) == config and existing:
            print(f"Already configured at {config_path}")
            return

        backup = oc / "config.plist.pre-francium-wifi"
        with tempfile.TemporaryDirectory(prefix=".francium-wifi-", dir=oc) as staging:
            staging = Path(staging)
            pending = staging / "config.plist"
            pending.write_bytes(updated)
            read_plist(pending)
            if not existing:
                shutil.copytree(bundle, staging / DRIVER)
                subprocess.run(["/usr/bin/codesign", "--verify", "--deep", "--strict",
                                str(staging / DRIVER)], check=True)
            if config_path.read_bytes() != original:
                raise ValueError("config.plist changed during staging. Retry with the current EFI.")
            if not backup.exists():
                with backup.open("xb") as file:
                    file.write(original)
            if not existing:
                (staging / DRIVER).rename(destination)
            pending.replace(config_path)
        subprocess.run(["/bin/sync"], check=True)
        print(f"Installed AirPort_RTW89 0.7.1. Rollback config: {backup}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("oc", type=Path)
    parser.add_argument("release_zip", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        install(args.oc.resolve(), args.release_zip.resolve(), args.check)
    except (OSError, KeyError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
