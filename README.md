# Chuwi AuBox Hackintosh

OpenCore configuration for the **Chuwi AuBox Ryzen 7 8745HS** with Radeon 780M graphics, tested on **macOS Tahoe 26.7.3**. The nullarc graphics driver is alpha.

## Setup

Follow the [installation guide](docs/INSTALL.md). Set the BIOS UMA frame buffer to **8 GB**, generate your own `MacPro7,1` SMBIOS values, and use **full-size DisplayPort** for 4K at 60 Hz.

## What works

| Feature | Status |
| --- | --- |
| Radeon 780M graphics | Metal acceleration through nullarc |
| Full-size DisplayPort | 4K at 60 Hz with HiDPI |
| Ethernet | Both RTL8125 ports |
| Stock RTL8852BE Wi-Fi | WPA2-Personal connection verified with AirPort_RTW89 0.7.1 on the test machine |
| Audio | Built-in analog jack. A tested full-speed USB audio device works with a USB-A to USB-C cable and through the Apple Keyboard Hub |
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

## Documentation

- [Installation](docs/INSTALL.md)
- [Wi-Fi status and test history](docs/WIFI.md)
- [USB audio tests](docs/USB-AUDIO.md), [BIOS tests](docs/USB-C-BIOS-TESTS.md), and [probe results](docs/usb-audio-probe-log.tsv)
- [Sleep and display tests](docs/SLEEP.md)
- [Hardware and technical notes](docs/NOTES.md) and [Mesa/RADV fix](docs/RADV-FIX.md)
- [Credits and third-party notices](THIRD_PARTY_NOTICES.md)
