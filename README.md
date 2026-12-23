# Chuwi AuBox Hackintosh

This EFI required a lot of dedication and time on my end. The result is a Mac Mini like hackintosh with everything needed, totally day to day usable and with hardware that you can service and data that you can recover if anything happens. A lot of tokens were burnt to provide you this EFI as is, if you think this helps you save a lot of time please consider buying me a coffee here : [https://ko-fi.com/devmau5](https://ko-fi.com/devmau5)

[<img src="https://storage.ko-fi.com/cdn/kofi3.png?v=3" alt="Buy me a coffee on Ko-fi" height="36">](https://ko-fi.com/devmau5)

OpenCore configuration for the **Chuwi AuBox Ryzen 7 8745HS** with Radeon 780M graphics, tested on **macOS Tahoe 26.7.3**. The nullarc graphics driver is alpha.

<img src="images/DSC04082.JPG" alt="Chuwi AuBox Hackintosh setup" width="640">

## Setup

Follow the [installation guide](docs/INSTALL.md). Set the BIOS UMA frame buffer to **8 GB**, generate your own `MacPro7,1` SMBIOS values, and keep OpenCore’s output resolution at `Max`. Use **full-size DisplayPort** for 4K60 at boot. The tested AOC U27G4R supports an opt-in [4K144 desktop mode](docs/DP144.md).

The GitHub EFI is ready for installation over Ethernet after you set SMBIOS.
It includes the Bluetooth configuration for the stock Realtek card.
To reproduce the stock Realtek Wi-Fi configuration from the tested SSD, run
`python3 scripts/install-francium-wifi.py EFI/OC` before copying the EFI to the
USB. The script downloads the pinned Wi-Fi bundles, verifies their checksums,
and enables the tested OpenCore entries. Radeon 780M acceleration and ARZOPA
refresh control require the macOS-side installation steps below. The EFI enables
`PhxXhciKick.kext` with `phxkick=5000` (5 ms), matching the reference SSD. This build was tested with a
**WD Blue SN580 1 TB** SSD, so the EFI omits NVMeFix. If you use a different
NVMe SSD, add [NVMeFix](https://github.com/acidanthera/NVMeFix) and enable it
under OpenCore’s `Kernel → Add` after Lilu.

## What works

| Feature | Status |
| --- | --- |
| Radeon 780M graphics | Metal acceleration through nullarc |
| Full-size DisplayPort only | 4K60 at boot. With the opt-in enabled, the AOC U27G4R automatically switches to 3840 × 2160 at 144 Hz with DSC after login and PhxBoot |
| ARZOPA USB-C only | Automatic 1920×1080 at 144 Hz with Metal. Guarded fast switch verified about 27–31 seconds after cold boot |
| DisplayPort and ARZOPA USB-C | Extended desktop at 4K60 and 1080p144 on the reference setup |
| Ethernet | Both RTL8125 ports |
| Stock RTL8852BE Wi-Fi | WPA2-Personal connection verified with AirPort_RTW89 0.7.1 on the test machine |
| Stock Realtek Bluetooth | Pairing and audio playback through a Bluetooth speaker verified on Tahoe 26.7.3 (`25G342`) |
| Audio | Built-in analog jack and USB audio through the included AuBox xHCI fix on Tahoe build `25G342` |
| Ryzen CPU power management | AMDRyzenCPUPowerManagement 0.7.2 loaded and matched the CPU after reboot |
| Storage and USB | NVMe and USB peripherals |
| S4 hibernate | Session restore verified with standard power and with USB-C power plus ARZOPA USB-C video, including full power removal |

### USB-C sleep and wake

On the AuBox 8745HS running Tahoe 26.7.3, the saved desktop returned at
1920×1080 and 144 Hz after both cables were disconnected. The test used
a dedicated USB-C power supply and a separate USB-C video cable to the
ARZOPA. Wi-Fi needed a manual off/on toggle during this test.

Use Apple menu → Sleep with hibernatemode 25. Wait until the computer
has fully powered off before unplugging it. Reconnect both cables to the
same ports, then power on. The screen may take a few seconds to return.

This requires the installed Phx wake service and AuBox display runtime.
Copying the EFI partition alone does not install macOS services. The
[USB-C startup script](tools/aubox-displays/usb-c-primary.sh) now recognizes
the four-lane HBR link seen on resume as well as HBR2. The earlier failed
restore and the limited number of full disconnect tests mean you should
save work before travel.

For an existing AuBox installation, run `sudo bash scripts/install-s4.sh`
from this checkout and restart. This updates the USB-C script and installs
the Realtek Wi-Fi helper. It checks for a disconnected DHCP interface
after boot or wake and attempts one power cycle if Wi-Fi is enabled.
Automatic Wi-Fi recovery still needs confirmation on hardware.

The bundled PhxAccel also includes the reference SSD's fix for a 1080p
DisplayPort signal whose firmware framebuffer advertises a larger surface.

The 4K144 startup switch was verified after reboot. The service also restored 4K60 for display and system sleep and reapplied 4K144 on wake. See [4K144 setup and verification](docs/DP144.md).

On the full-size DisplayPort output, “Looks like 1920 × 1080” is HiDPI scaling of the 4K signal. The ARZOPA USB-C output has a native 1920 × 1080 mode with 60 Hz and 144 Hz options.

The included EFI now uses PhxBringup build 47 from the NullARC VCN branch.
On the reference AuBox, the owner reported significantly smoother desktop
motion after upgrading from build 34. Metal and 4K144 were verified after
reboot. Occasional short streaks of colored pixels remain under investigation.
See [build provenance and validation](docs/VCN.md).

## Limitations

| Feature | Status |
| --- | --- |
| HDMI | Firmware-limited to HDMI 1.4 rates. Use DisplayPort for 1440p or 4K |
| DisplayPort after a USB-C-only boot | A DP cable is detected, but the driver cannot initialize the DP link from that boot state. Boot with both monitors connected to use both |
| USB-C display compatibility | Automatic USB-C-only activation is configured for the reference ARZOPA and AuBox USB-C port |
| USB-C file transfers | External-drive file copies remain untested |
| USB audio compatibility | The xHCI fix is verified on the AuBox with Tahoe build `25G342` and the ADAM Audio D3V. Other speakers and macOS builds need testing |
| Wi-Fi WPA3 and AirDrop | WPA3-only join unverified. AirDrop is unavailable in this configuration |
| Hardware video decoding | VCN-capable kernel driver included. VCN bring-up and hardware decoding on the AuBox are still pending |
| Display power cycling | Earlier repeated off/on cycles could crash WindowServer. Repeat-cycle stability with the updated Metal plugin is unverified |

## Ryzen CPU power management

The EFI enables AMDRyzenCPUPowerManagement 0.7.2 from [QiRanChenk's 8745HS EFI](https://github.com/QiRanChenk/MECHREVO-WUJIE15XA-8745HS-Hackintosh/tree/1ad2513d9c6e876b68393867e61caa4246232c00).
The kext loaded and matched the CPU after reboot on the reference AuBox.
The EFI omits `ryzenidle=1` for this trial. Power savings and sleep behavior
with the kext still need testing. See the [CPU and power notes](docs/NOTES.md#cpu--power).

## WindowServer memory fix

The reference SSD uses a patched NVMTLDriver that limits the IOSurface
backing cache to 128 MiB and 128 entries per device. The old cache could
keep two backings for the same IOSurface alive indefinitely. The regression
test reproduced that retention with the old driver and passed with the
patched driver. The patched driver also passed 600 GPU readback rounds.

The patch applies to the macOS-side Metal plugin, which is installed
separately from OpenCore. See the
[installation notes](docs/INSTALL.md#3-install-radeon-780m-metal).

## Bluetooth on macOS Tahoe

The included EFI maps the stock Realtek radio (`0BDA:B85B`) to internal USB
port `XHC0 → HS05` and loads RealtekBluetoothFirmware 1.0.0 and BlueToolFixup
2.7.2 after Lilu. Boot with this EFI, pair the speaker in **System Settings →
Bluetooth**, then select it under **Sound → Output**. The test machine also
recognized the JBL Live 770NC as a stereo Bluetooth output.

## USB audio on macOS Tahoe

The included EFI enables the xHCI work-loop fix for **macOS 26.7.3
(`25G342`)** on the AuBox. It services isochronous completions before the
audio queue drains. It applies at the USB controller and has no speaker
vendor or product ID restriction. Keep the included `PhxXhciKick.kext` and
the reference `phxkick=5000` and `wujiexhci=1` boot arguments. The
current Tahoe patch services ring 2 only when events are ready.

The ADAM Audio D3V played cleanly through both direct USB-C and USB-A
with a USB-C adapter. The USB-A hardware trace recorded zero ring
underruns. The fix is intended for class-compliant USB audio devices
that use the same xHCI path. Compatibility with other devices has not been verified. Check
`sw_vers -buildVersion` before using the entry on another macOS
installation. Disable the `AuBox 25G342` xHCI entry in OpenCore's
`Kernel → Patch` before booting a different build until it has been
verified there.

[USB audio test results and recovery notes](docs/USB-AUDIO.md#15-work-loop-servicing-eliminates-the-underruns-on-the-test-ssd)

## ARZOPA USB-C display

Install the included `PhxAccel.kext` and the [AuBox display runtime](docs/INSTALL.md#4-set-up-the-arzopa-usb-c-display).
OpenCore supplies `phxfb-usbc-test` to publish a second framebuffer. Keep
`UEFI/Output/Resolution=Max` so DisplayPort boots at 4K. With the ARZOPA as the
only connected screen, the runtime checks that the same WindowServer process
is drawing frames across multiple samples before opening GPU clients. It then
switches to 1080p144 and removes the firmware framebuffer from the desktop.
If the early readiness check does not pass, the service waits for the full
PhxBoot check. A brief blank interval during DisplayPort link training is normal.
Restart can still stall with only the ARZOPA connected.

With both screens connected at boot, full-size DisplayPort keeps its
firmware-selected mode. AuBox Displays provides 60/144 Hz controls for the
ARZOPA as a second display, and the automatic activation service verifies its
EDID before attempting 144 Hz. The updated framebuffer driver reports a
disconnected full-size DisplayPort output while the ARZOPA is active. The
automatic USB-C-only path uses the saved ARZOPA EDID and expects the validated
board runtime, firmware, timing plans, and VBIOS described in the installation
guide.

**Pointer responsiveness on USB-C only.** Once the ARZOPA is online at
1920×1080 and 144 Hz, the startup script sets `debug.nvaccel_iop_vsync=0`
to skip the driver's extra wait for frame completion. This improved mouse
targeting on the test machine. The monitor still runs at 144 Hz. The script
restores the previous setting on normal cleanup if it changed it. DisplayPort
and dual-display startup retain their existing settings.

If you notice tearing or uneven scrolling, run
`sudo sysctl -w debug.nvaccel_iop_vsync=1` to restore frame pacing for the
current session. The next USB-C-only 144 Hz activation reapplies the tweak.

Build the menu-bar app as your logged-in user with
`tools/aubox-displays/build.sh "/Library/Application Support/AuBox Displays"`.
Run [the login item installer](tools/aubox-displays/install-login-item.sh) if
you want the app to start at login. The refresh controls require administrator
authentication. The automatic startup service runs after installation without
asking for a password.

## Video memory boot arguments

The reference BIOS reserves **8 GiB UMA**. The bundled drivers use the reference
budgets shown below. The experimental builds from commit `a4471c1` supported
lower limits through optional boot arguments in MiB. The current bundles do
not read these arguments. The pre-test drivers were restored during recovery
from a graphics startup stall. The cause of the stall remains unconfirmed.

If testing the experimental builds, use the matching PhxBringup and PhxAccel
pair. Add the desired arguments to OpenCore’s `NVRAM → Add` entry for
`7C436110-AB2A-4BBB-A880-FE41995C9F82 → boot-args`, then reboot.

| Argument example | What it controls | Default | Accepted values |
| --- | --- | ---: | ---: |
| `phxradvvram=4096` | RADV high-memory budget per client. The 256 MiB CPU-visible aperture is separate | 6144 MiB | 512–6144 MiB |
| `phxradvgtt=4096` | RADV GPU-accessible system-memory budget per client | 6144 MiB | 512–6144 MiB |
| `phxmetalvram=3072` | PhxAccel surface-allocation budget | 3840 MiB | 512–3840 MiB |

Omitted and out-of-range values use the defaults. The default configuration
and `phxradvvram=4096` were boot-tested with Metal and USB-C 1080p144.
Non-default GTT and PhxAccel surface limits still need hardware testing.
A lower budget can cause graphics allocations to fail under load.

Check the effective values after boot.

```bash
ioreg -l -w0 | grep -E 'phx-radv-(hi|gtt)-mib|PhxFBMetalVramCapMiB'
system_profiler SPDisplaysDataType
```

[GPU memory source patch](patches/phx-gpu-memory-budgets.patch)

## Documentation

- [Installation](docs/INSTALL.md)
- [Wi-Fi status and test history](docs/WIFI.md)
- [USB audio tests](docs/USB-AUDIO.md), [BIOS tests](docs/USB-C-BIOS-TESTS.md), and [probe results](docs/usb-audio-probe-log.tsv)
- [Sleep and display tests](docs/SLEEP.md)
- [Hardware and technical notes](docs/NOTES.md) and [Mesa/RADV fix](docs/RADV-FIX.md)
- [Credits and third-party notices](THIRD_PARTY_NOTICES.md)
