# Chuwi AuBox Hackintosh

This EFI required a lot of dedication and time on my end. The result is a Mac Mini like hackintosh with everything needed, totally day to day usable and with hardware that you can service and data that you can recover if anything happens. A lot of tokens were burnt to provide you this EFI as is, if you think this helps you save a lot of time please consider buying me a coffee here : [https://ko-fi.com/devmau5](https://ko-fi.com/devmau5)

[<img src="https://storage.ko-fi.com/cdn/kofi3.png?v=3" alt="Buy me a coffee on Ko-fi" height="36">](https://ko-fi.com/devmau5)

OpenCore configuration for the **Chuwi AuBox Ryzen 7 8745HS** with Radeon 780M graphics, tested on **macOS Tahoe 26.7.3**. The nullarc graphics driver is alpha.

## Setup

Follow the [installation guide](docs/INSTALL.md). Set the BIOS UMA frame buffer to **8 GB**, generate your own `MacPro7,1` SMBIOS values, and use **full-size DisplayPort** for 4K at 60 Hz.

The GitHub EFI is ready for installation over Ethernet after you set SMBIOS.
To reproduce the stock Realtek Wi-Fi configuration from the tested SSD, run
`python3 scripts/install-francium-wifi.py EFI/OC` before copying the EFI to the
USB. The script downloads the pinned Wi-Fi bundles, verifies their checksums,
and enables the tested OpenCore entries. Radeon 780M acceleration and ARZOPA
refresh control require the macOS-side installation steps below.

## What works

| Feature | Status |
| --- | --- |
| Radeon 780M graphics | Metal acceleration through nullarc |
| Full-size DisplayPort | 4K at 60 Hz with HiDPI |
| Ethernet | Both RTL8125 ports |
| Stock RTL8852BE Wi-Fi | WPA2-Personal connection verified with AirPort_RTW89 0.7.1 on the test machine |
| Audio | Built-in analog jack. A tested full-speed USB audio device plays cleanly through the Apple Keyboard Hub or directly over USB-A with the mouse receiver connected |
| Storage and USB | NVMe and USB peripherals |
| S4 hibernate | Sleep and resume verified |

## Limitations

| Feature | Status |
| --- | --- |
| HDMI | Firmware-limited to HDMI 1.4 rates. Use DisplayPort for 1440p or 4K |
| USB-C video | Native 1080p60 verified with USB-C as the sole display at boot and OpenCore resolution set to `1920x1080` |
| USB-C file transfers | External-drive file copies remain untested |
| Direct USB-C audio | The tested full-speed USB audio device stutters over a direct USB-C to USB-C cable |
| Wi-Fi WPA3, Bluetooth, and AirDrop | WPA3-only join unverified. Stock Bluetooth is unreliable and AirDrop is unavailable |
| Hardware video decoding | VCN unavailable |
| Display power cycling | Repeated off/on cycles can crash WindowServer. See the sleep notes for the workaround |

## Experimental USB-C refresh control

AuBox Displays is a menu-bar app for the tested AuBox and ARZOPA setup. It switches
the ARZOPA between 1080p60 and 1080p144 while the primary DisplayPort display stays
at its firmware-selected mode. Both refresh rates worked in an extended desktop
during the driver trials. The menu-bar app was verified to activate 1080p144. Automatic
activation after restart still needs a live test.

The app requires the experimental second framebuffer and a working AuBox USB-C runtime.
`EFI/OC/config.plist` supplies the framebuffer's `phxfb-usbc-test` flag from OpenCore's
`NVRAM/Add` block, so it is armed on every boot. To add the same key to an
already-installed EFI, run
[`scripts/install-usbc-framebuffer-arming.sh`](scripts/install-usbc-framebuffer-arming.sh)
with `sudo`; it changes only that key and backs the config up first. The flag only publishes
the second framebuffer. The ARZOPA stays dark in a dual-display setup until a
mode is selected. Wait for PhxBoot to finish its graphics startup checks before
switching modes. The app requests administrator authentication for the switch.
The runtime must already have the board-specific
`dmubboot` and `fb1cfg` tools, timing plans, firmware, and the validated ARZOPA EDID. The
desktop helper also refers to local paths for the plan sources and VBIOS. This
repository includes the app and switch helpers. Hardware support for other USB-C
ports, machines, or monitors needs separate validation.

With the experimental runtime already set up, copy `menu-switch.sh` and
`desktop-usbc.sh` from [the app source](tools/aubox-displays) into that runtime
directory and run `tools/aubox-displays/build.sh /path/to/runtime`. Open the app
from `~/Applications`. The app is menu-bar only, so macOS does not relaunch it at
login: run [`tools/aubox-displays/install-login-item.sh`](tools/aubox-displays/install-login-item.sh)
as yourself, not with `sudo`, to install a per-user LaunchAgent that starts it at
every login. `--remove` undoes it, and the app's output goes to
`~/Library/Logs/AuBoxDisplays.log`. See [display test notes](docs/NOTES.md#display-dp-vs-hdmi-vs-usb-c)
for the verified configurations.

Automatic ARZOPA activation is available through
[`install-auto-activation.sh`](tools/aubox-displays/install-auto-activation.sh).
Run the installer once with administrator privileges and the validated runtime
and timing-plan directories. The service waits for PhxBoot to finish, checks
that DisplayPort is primary, and verifies the ARZOPA's EDID before trying
1080p144, with 1080p60 as a fallback. It leaves single-display boot timing to
the firmware. Automatic activation needs no password after installation.

## Documentation

- [Installation](docs/INSTALL.md)
- [Wi-Fi status and test history](docs/WIFI.md)
- [USB audio tests](docs/USB-AUDIO.md), [BIOS tests](docs/USB-C-BIOS-TESTS.md), and [probe results](docs/usb-audio-probe-log.tsv)
- [Sleep and display tests](docs/SLEEP.md)
- [Hardware and technical notes](docs/NOTES.md) and [Mesa/RADV fix](docs/RADV-FIX.md)
- [Credits and third-party notices](THIRD_PARTY_NOTICES.md)
