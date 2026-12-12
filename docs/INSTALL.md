# Install Tahoe on the Chuwi AuBox 8745HS

The reference setup runs **Tahoe 26.7.3 (25G342)** with Radeon 780M Metal,
3840×2160 at 60 Hz on full-size DisplayPort, an extended ARZOPA at 1920×1080
and 144 Hz over USB-C, stock RTL8852BE Wi-Fi and Bluetooth, Ethernet and ADAM Audio D3V.

A fresh GitHub checkout supplies the OpenCore template and installer scripts.
For an exact reinstall, use the matching `PhxGPU` build and board-specific
ARZOPA runtime from your working installation or its restore archive. Those
runtime files are separate from the EFI. The upstream nullarc release provides
a starting point for a new build.

## 1. Prepare the recovery EFI

1. Set the BIOS UMA frame buffer to **8 GB**, use UEFI boot, and disable Secure
   Boot and Fast Boot. Connect the main monitor to full-size DisplayPort and plug
   in Ethernet. Leave the ARZOPA disconnected until the primary GPU is working.
2. On a new machine, generate a **MacPro7,1** identity with
   [GenSMBIOS](https://github.com/corpnewt/GenSMBIOS). In
   `EFI/OC/config.plist`, fill `PlatformInfo/Generic/SystemSerialNumber`,
   `MLB`, `SystemUUID` and `ROM`. Use the machine's Ethernet MAC for the
   six-byte `ROM` field. When replacing an SSD in the same machine, keep its
   existing four values.
3. For the tested stock RTL8852BE Wi-Fi setup, run the following from the
   repository root on macOS. This fetches pinned upstream bundles, verifies
   their checksums, and enables the tested Wi-Fi entries. The EFI also includes
   the stock Realtek Bluetooth setup. See [Bluetooth on macOS Tahoe](../README.md#bluetooth-on-macos-tahoe).

   ```bash
   python3 scripts/install-francium-wifi.py EFI/OC
   plutil -lint EFI/OC/config.plist
   ```

   If you are reusing the Wi-Fi-enabled EFI from your working SSD, validate its
   existing plist and use that copy. Ethernet is the install network in either
   case. See [Wi-Fi details](WIFI-SUMMARY.md).

4. For online Recovery, put the Tahoe `BaseSystem.dmg` and matching
   `BaseSystem.chunklist` in `com.apple.recovery.boot` at the root of a FAT32
   USB volume. Put the prepared `EFI` directory beside it and check that
   `EFI/BOOT/BOOTx64.efi` exists.
5. For an offline installer, create it with the Tahoe install application and
   copy the prepared `EFI` directory to the root of the USB's mounted EFI
   system partition.

   ```bash
   sudo "/Applications/Install macOS Tahoe.app/Contents/Resources/createinstallmedia" --volume /Volumes/MyUSB
   ```

## 2. Install macOS and boot from the new disk

Start from the USB's UEFI entry. Choose macOS Recovery or the installer in
OpenCore. Press Space if the recovery entry is hidden. In Disk Utility, use
**View → Show All Devices** and identify the new SSD by model and capacity.
Initialize the new SSD with **GUID Partition Map** and **APFS**. Keep the old
SSD as a fallback and data source.

Use the USB's OpenCore picker for each installer continuation until Setup
Assistant finishes. Recovery may load a different build from the reference
system. Check `sw_vers` before installing the GPU runtime.

On the installed desktop, identify the new internal EFI system partition with
`diskutil list internal physical` and mount it with
`sudo diskutil mount <ESP_ID>`. Copy the prepared `EFI` folder to its root
and test booting the SSD directly. Keep the recovery USB available.

OpenCore reapplies the configured `boot-args`, `csr-active-config` and
`phxfb-usbc-test`. The reference EFI enables `PhxXhciKick.kext` with
`phxkick=5000` and keeps `UEFI/Output/Resolution=Max` for 4K DisplayPort.
The reference SSD is a **WD Blue SN580 1 TB** and was tested without NVMeFix.
For a different NVMe SSD, copy [NVMeFix](https://github.com/acidanthera/NVMeFix)
to `EFI/OC/Kexts` and enable it under `Kernel → Add` after Lilu before
copying the EFI to the SSD. The latter is consumed when PhxAccel publishes the second
framebuffer, so it can be absent while macOS is running. Leave `phxfb-boot` out
of OpenCore's `NVRAM/Add`. PhxBoot manages that temporary flag. A normal SSD
swap needs no NVRAM reset or replay.

## 3. Install Radeon 780M Metal

Run from the repository root on the installed system. Verify that
`csrutil status` and `csrutil authenticated-root status` show disabled, as
configured by the EFI. Choose the `PhxGPU` directory before running the commands.

- **Exact restore.** Extract your restore archive and use its `PhxGPU` folder.
  This preserves the rebuilt Metal plugin and patched RADV library as a pair.
  The archive also contains the working firmware, helper scripts, ARZOPA
  runtime and the system and NVRAM baselines. Extract the archive on the new
  SSD before running the setup commands. Its private reinstall handoff lists
  the archive checksum.
- **New installation.** Extract the `PhxGPU` folder from the
  [nullarc 0.4.0-alpha release](https://github.com/luuumi-dev/nullarc/releases/tag/v0.4.0-alpha)
  and use it to start. The reference SSD uses a locally rebuilt Metal plugin
  and a patched RADV library. See [the RADV build notes](RADV-FIX.md) for the
  patch and build provenance. For a build from source, apply the
  [IOSurface cache patch](../patches/nvmtl-iosurface-cache.patch) to
  `src/nmplugin/NVMTLDevice.m` before rebuilding the Metal plugin. Use the
  resulting bundle with its matching RADV library. Updating only the EFI
  leaves the installed Metal plugin in place.

```bash
phxgpu="/path/to/extracted/PhxGPU"
test -d "$phxgpu/NVMTLDriver.bundle" && test -d "$phxgpu/nvmtl"
```

Proceed once both directories are present.

```bash
sudo ditto Library/Extensions/PhxAccel.kext /Library/Extensions/PhxAccel.kext
sudo chown -R root:wheel /Library/Extensions/PhxAccel.kext
sudo chmod -R go-w /Library/Extensions/PhxAccel.kext

sudo install -d -o root -g wheel -m 755 /Users/Shared/gpu
sudo install -o root -g wheel -m 755 scripts/bringup5.sh scripts/full.sh scripts/kinst.sh scripts/phxboot.sh /Users/Shared/gpu/
sudo ditto scripts/fw /Users/Shared/gpu/fw
sudo ditto scripts/phxctl /Users/Shared/gpu/phxctl
sudo install -o root -g wheel -m 755 scripts/phxmode /Users/Shared/gpu/phxctl/
sudo chown -R root:wheel /Users/Shared/gpu
sudo chmod -R go-w /Users/Shared/gpu
sudo /Users/Shared/gpu/kinst.sh
```

Confirm that the script reports `aux KC published` before proceeding.

```bash
gpu=/System/Library/CoreServices/CoreTypes.bundle/Contents/Library/PhxGPU
sudo ditto "$phxgpu" "$gpu"
sudo chown -R root:wheel "$gpu"
sudo chmod -R a+rX,go-w "$gpu"
sudo install -d -o root -g wheel -m 755 /Library/GPUBundles
sudo ln -sfn "$gpu/NVMTLDriver.bundle" /Library/GPUBundles/NVMTLDriver.bundle
sudo ln -sfn "$gpu/nvmtl" /Library/GPUBundles/nvmtl
sudo install -o root -g wheel -m 644 scripts/nvrm610.conf "$gpu/nvmtl/"
codesign --verify --strict "$gpu/NVMTLDriver.bundle"

sudo install -d -m 755 /usr/local/bin /usr/local/libexec
sudo install -o root -g wheel -m 755 scripts/phxdisplay.sh scripts/vtdec-guard.sh /usr/local/bin/
sudo install -o root -g wheel -m 755 scripts/gpucg.sh scripts/phxdisplaywake.sh scripts/phxwake.sh scripts/phxwaked /usr/local/libexec/
for service in phxboot phxdisplay phxwake vtdecguard; do
    sudo install -o root -g wheel -m 644 "LaunchDaemons/local.$service.plist" /Library/LaunchDaemons/
done
sudo touch /Users/Shared/gpu/phxboot-m2
```

Restart on DisplayPort. Wait for `done` and `PhxAMDFB armed for the next boot`
in `/var/log/phxboot.log`. If this was a first boot through the firmware
framebuffer, restart once more after PhxBoot arms it. Verify Metal and a primary
3840×2160 desktop at 60 Hz. In System Settings → Displays, select
the 1920×1080 HiDPI UI to match the reference scaling.

## 4. Set up the ARZOPA USB-C display

This setup uses the tested AuBox USB-C port and ARZOPA EDID. It supports
USB-C-only startup and extended desktop with full-size DisplayPort. Install the Intel-compatible Command Line
Tools if `/usr/bin/python3 --version` or `xcrun --find swiftc` fails.

The installer needs the validated runtime directory containing `aux-probe`,
`dmubboot`, `fb1cfg`, `make-pattern-plans.py` and `arzopa-edid.log`. The
timing directory must contain `hdmimode.py` and the matching `plan_*.txt` files.
The restore archive has those directories under
`Library/Application Support/AuBox Displays` and its `plans` subdirectory.
For a new board, use that board's VBIOS dump. The USB-C-only path is validated
on the reference AuBox and ARZOPA. It verifies the reference firmware and
VBIOS checksums before initializing DAL. Other VBIOS revisions need separate
validation. See
[`dump-vbios.sh`](../scripts/dump-vbios.sh) and the
[display test notes](NOTES.md#display-dp-vs-hdmi-vs-usb-c).

```bash
runtime_source="/path/to/validated/AuBox Displays"
vbios="/path/to/this-AuBox/vbios.bin"
sudo install -o root -g wheel -m 600 "$vbios" /Users/Shared/gpu/vbios.bin
sudo tools/aubox-displays/install-auto-activation.sh "$runtime_source" "$runtime_source/plans"
```

With only the ARZOPA connected at boot, the daemon waits for the same
WindowServer process to draw frames across multiple samples before opening GPU
clients. It then activates **1080p144** and hides the firmware framebuffer.
The guarded switch reached the new mode in about 27–31 seconds on the
reference system. When the early readiness check does not pass, the daemon
waits for the full PhxBoot check.
With both monitors connected, the daemon waits for PhxBoot, checks the
ARZOPA’s EDID, and tries **1080p144**, then **1080p60**. Build and install the
menu app as your logged-in user for refresh-rate switching in the dual-display
setup.

```bash
runtime='/Library/Application Support/AuBox Displays'
tools/aubox-displays/build.sh "$runtime"
tools/aubox-displays/install-login-item.sh
sudo "$runtime/fb1cfg" show
```

In System Settings → Displays, arrange the ARZOPA as an extended display.
If it stays dark, verify the port and cable, then check
`/var/log/aubox-usbc-video.log` and `/var/log/aubox-usbc-primary.log`.
To use both monitors, attach DisplayPort before boot. Plugging in DisplayPort
after a USB-C-only boot still requires a restart to initialize its video link.

For an existing validated runtime, back up its startup scripts, install
the updated PhxAccel using section 3, then update the USB-C helpers from the
repository root and reboot.

```bash
runtime='/Library/Application Support/AuBox Displays'
sudo install -o root -g wheel -m 755 tools/aubox-displays/auto-activate.sh tools/aubox-displays/usb-c-primary.sh "$runtime/"
sudo install -o root -g wheel -m 644 tools/aubox-displays/display-topology.py "$runtime/"
```

## 5. Restore audio, Wi-Fi and power settings

- In System Settings → Sound → Output select **ADAM Audio D3V** if connected.
  The reference format in Audio MIDI Setup is **48 kHz**. USB-A worked with the
  mouse receiver attached, as did the Apple Keyboard Hub. Direct USB-C audio
  stuttered in the tested setup. The built-in output works with the supplied
  EFI. See [the working USB audio connections](USB-AUDIO.md#10-working-connections-and-usb-c-file-transfers).
- Join a WPA2-Personal network and verify that both `com.rtw89` kexts report
  0.7.1. Test Ethernet and Wi-Fi independently.
- Match the reference AC power settings. This keeps system sleep enabled and
  disables the display idle timeout. Check hibernate and wake after the GPU and
  displays are stable. Repeated display power cycling can crash WindowServer.

  ```bash
  sudo pmset -a hibernatemode 25 standby 0 autopoweroff 0 powernap 0 displaysleep 0 disablesleep 0 sleep 10 disksleep 10
  pmset -g custom
  ```

## 6. Verify after a cold boot

```bash
sw_vers
system_profiler SPDisplaysDataType SPAudioDataType
ioreg -rc PhxAMDFB -d1 | grep -E 'PhxFBHead|PhxFBOnline|PhxFBRefreshMilliHz'
kmutil showloaded | grep -E 'PhxAccel|PhxBringup|com\.rtw89'
tail -40 /var/log/phxboot.log
tail -10 /var/log/aubox-usbc-primary.log
```

Look for Radeon 780M Metal, DisplayPort at 4K60, ARZOPA at 1080p144, continuous
audio, and both Wi-Fi kexts. Confirm the menu app starts at login.

If accelerated boot is unstable, use the backup EFI or Recovery. On the
installed system, create the PhxBoot kill switch and clear the temporary
framebuffer flag before rebooting.

```bash
sudo touch /Users/Shared/gpu/phxboot-off
sudo nvram -d phxfb-boot
```

If using Recovery, create the marker under `Users/Shared/gpu` on the installed
system's mounted Data volume. A missing `phxfb-boot` flag is already suitable
for the firmware framebuffer. See [the hardware notes](NOTES.md) for
troubleshooting.
