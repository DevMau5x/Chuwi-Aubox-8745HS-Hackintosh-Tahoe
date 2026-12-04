# Install guide — Chuwi AuBox 8745HS, macOS Tahoe 26

Assumes a USB stick, wired Ethernet and a monitor on the **full-size DisplayPort**.

## 0. BIOS
- UMA Frame Buffer Size = **8G** (required).
- Secure Boot = Disabled; boot mode UEFI; fast boot off.
- Keep a backup of your existing EFI on a second USB stick.

## 1. macOS installer USB
- On a Mac (or this machine once running), create a Tahoe installer:
  `sudo /Applications/Install\ macOS\ Tahoe.app/Contents/Resources/createinstallmedia --volume /Volumes/MyUSB`
- Mount the USB ESP and copy this repo's `EFI/` onto it (so the USB has `EFI/EFI/BOOT` + `EFI/EFI/OC`).
- For online Recovery, use a FAT32 volume with `com.apple.recovery.boot` at its
  root. Put the Tahoe `BaseSystem.dmg` and matching `BaseSystem.chunklist` in
  that directory and the prepared `EFI` folder next to it. Boot via
  `EFI/BOOT/BOOTx64.efi` and use wired Ethernet for installation.

## 2. SMBIOS (required)
The shipped `config.plist` has placeholders. Generate a **MacPro7,1** set with
[GenSMBIOS](https://github.com/corpnewt/GenSMBIOS) and fill:
- `PlatformInfo/Generic/SystemSerialNumber`, `MLB`, `SystemUUID`
- `ROM` = your ethernet MAC (hex, no separators)
Keep `SystemProductName = MacPro7,1`. Validate: `plutil -lint EFI/OC/config.plist`.

The checked-in EFI uses Ethernet for installation. To enable the tested stock
RTL8852BE Wi-Fi setup, run the following from the repository root on macOS and
copy the resulting EFI to the USB:

```bash
python3 scripts/install-francium-wifi.py EFI/OC
```

The script fetches and verifies the OpenCore Legacy Patcher Wi-Fi bundles and
FranciumOS AirPort_RTW89 0.7.1, then applies the Tahoe scan compatibility patch
to the local copy. It enables the boot entries in dependency order. See
[Wi-Fi details](WIFI-SUMMARY.md).

## 3. Install macOS
- Boot the USB (OpenCore picker) → install macOS to the internal disk (APFS).
- After install, mount the internal ESP and copy `EFI/` there so the disk boots standalone.

## 4. GPU runtime (post-install, on the installed system)
Run from this repo root, with sudo:
```bash
# PhxAccel into the Auxiliary kernel collection
sudo ditto Library/Extensions/PhxAccel.kext /Library/Extensions/PhxAccel.kext
sudo chown -R root:wheel /Library/Extensions/PhxAccel.kext
sudo chmod -R go-w /Library/Extensions/PhxAccel.kext
sudo mkdir -p /Users/Shared/gpu
sudo cp -R scripts/* /Users/Shared/gpu/           # bring-up, phxctl, fw, kinst, ...
sudo BK=/Users/Shared/gpu/backup /Users/Shared/gpu/kinst.sh

# Metal plugin: download PhxGPU from the nullarc v0.4.0 release
#   https://github.com/luuumi-dev/nullarc/releases/download/v0.4.0-alpha/nullarc-0.4.0-alpha.zip
#   unzip; use its PhxGPU/ (NVMTLDriver.bundle + nvmtl).
H=/System/Library/CoreServices/CoreTypes.bundle/Contents/Library/PhxGPU
sudo mkdir -p "$H"
sudo ditto /path/to/nullarc-0.4.0-alpha/PhxGPU/NVMTLDriver.bundle "$H/NVMTLDriver.bundle"
sudo ditto /path/to/nullarc-0.4.0-alpha/PhxGPU/nvmtl "$H/nvmtl"
sudo chmod -R 755 "$H"
sudo mkdir -p /Library/GPUBundles
sudo ln -sfn "$H/NVMTLDriver.bundle" /Library/GPUBundles/NVMTLDriver.bundle
sudo ln -sfn "$H/nvmtl" /Library/GPUBundles/nvmtl
sudo cp scripts/nvrm610.conf /Library/GPUBundles/nvmtl/nvrm610.conf

# helper scripts + daemons
sudo install -m755 scripts/phxdisplay.sh scripts/vtdec-guard.sh scripts/gpuclk.sh /usr/local/bin/
sudo mkdir -p /usr/local/libexec
sudo install -m755 scripts/gpucg.sh scripts/phxdisplaywake.sh scripts/phxwake.sh scripts/phxwaked /usr/local/libexec/
for p in LaunchDaemons/*.plist; do sudo install -m644 "$p" /Library/LaunchDaemons/; sudo launchctl load -w "/Library/LaunchDaemons/$(basename $p)"; done
```
Create the M2 arming marker with `sudo touch /Users/Shared/gpu/phxboot-m2`, then
reboot. Wait for `done` and `PhxAMDFB armed for the next boot` in
`/var/log/phxboot.log`. If this was a fresh install and the desktop is still
using the firmware framebuffer, restart again after PhxBoot arms it. Keep
`phxfb-boot` out of OpenCore's NVRAM Add list so the failure fallback can clear it.

The tested SSD also uses a locally rebuilt Metal plugin and a patched RADV
library. See [the RADV build notes](RADV-FIX.md) for the latter.

## 5. Display / 4K
- Use the **full-size DisplayPort**. OpenCore `UEFI/Output/Resolution=Max` lets the GOP light 4K@60.
- HDMI only gives ≤1920-wide modes (firmware 1.4 limit). For an ARZOPA connected as the sole
  display over USB-C, `UEFI/Output/Resolution=1920x1080` gave a native 1080p60 desktop after restart.
  The ARZOPA did not appear as a second display when connected after booting with DisplayPort.
  See [display notes](NOTES.md#display-dp-vs-hdmi-vs-usb-c).

## 6. WiFi / audio / sleep
- Wi-Fi: with the stock RTL8852BE setup enabled in step 2, join a WPA2-Personal
  network and verify that both `com.rtw89` kexts report 0.7.1.
- Audio: `alcid=21` is set; built-in jack works. Full-speed USB DACs loop (see NOTES).
- Sleep (S4): `sudo pmset -a hibernatemode 25 standby 0 autopoweroff 0 powernap 0`.
  **For stable video, never power-cycle the display:** `sudo pmset -a displaysleep 0 disablesleep 1`
  (the display off/on cycle triggers a nullarc capture-surface crash; see NOTES).

## 7. Verify
```bash
ioreg -rc IOFramebuffer -d1 | grep '^+-o'      # PhxAMDFB = GPU mode
system_profiler SPDisplaysDataType | grep -iE "Metal|Resolution"
kmutil showloaded | grep -iE "PhxAccel|PhxBringup|AirportRTW|AppleALC"
```

## Recovery
- Black screen / boot loop: OpenCore picker → Reset NVRAM, or boot your backup EFI USB.
- GPU misbehaviour: `sudo touch /Users/Shared/gpu/phxboot-off && sudo reboot` (firmware framebuffer).
- See docs/NOTES.md for the full list of tried fixes and limitations.
