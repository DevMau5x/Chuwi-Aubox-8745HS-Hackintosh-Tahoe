# Chuwi AuBox (Ryzen 7 8745HS / Radeon 780M) — macOS Tahoe 26 hackintosh

A working OpenCore + nullarc snapshot for the **Chuwi AuBox** mini PC (AMD Ryzen 7 8745HS,
Radeon 780M RDNA3 iGPU), running **macOS Tahoe 26.7.x** with GPU acceleration, 4K@60, WiFi,
audio and S4 hibernate/wake.

> Alpha GPU driver (nullarc). Read [What doesn't work / caveats](#what-doesnt-work--caveats) before relying on this machine.

## Hardware

| Part | Spec |
|---|---|
| CPU | AMD Ryzen 7 8745HS (8C/16T, Zen 4, Hawk Point) |
| iGPU | Radeon 780M (PCI `1002:1900` rev b3, RDNA3) |
| WiFi/BT | Realtek RTL8852BE (`10ec:b852`) |
| Ethernet | 2× Realtek RTL8125 2.5G |
| Audio | Conexant `14f1:1f87` on AMD HD Audio (`1022:15e3`) + GPU HDMI audio (`1002:1640`) |
| Display outs | HDMI (1.4-limited by firmware), **full-size DisplayPort (direct, 4K@60)**, 2× USB-C (USB4) |
| BIOS | UMA Frame Buffer = **8G** |
| SMBIOS | `MacPro7,1` |

## What works

- **GPU acceleration** — Radeon 780M, Metal 3, desktop compositing (nullarc PhxBringup + PhxAccel + NVMTL Metal plugin).
- **4K@60 + HiDPI** over the **full-size DisplayPort** (firmware GOP lights it; PhxAMDFB adopts). No tearing (K8 dbuf).
- **WiFi** — the stock RTL8852BE **does not work on Tahoe**: `AirportRTW` loads but scan/association fails. **Swap to Intel AX210/AX200** — see [docs/WIFI.md](docs/WIFI.md). Ethernet (RTL8125) works.
- **Audio** — built-in Conexant via `AppleALC alcid=21` + `SimpleHDA`; analog jack clean.
- **Ethernet** — RTL8125 via `RTL812xLucy`.
- **CPU** — name shown as 8745HS (RestrictEvents). AMD PM kext (`AMDRyzenCPUPowerManagement`+`ryzenidle=1`) was tested and **removed** (no benefit, caused issues); dummy PM is stable.
- **S4 hibernate + wake** — desktop restores in ~4 s (`WujieSleepPolicy` + hibernate-resume kexts + `phxwake`). Verified end-to-end: same WindowServer process across the cycle (true RAM restore), identical 4K mode, wake gate open, zero dbuf timeouts, and **graphics performance unchanged** (52–59 fps after wake vs 57 before). See [docs/SLEEP.md](docs/SLEEP.md).
- USB, NVMe, sleep of the display.

## What doesn't work / caveats

- **HDMI is firmware-limited to HDMI 1.4 rates** (~300 MHz, width ≤1920). 4K/1440p over HDMI falls back to 800×600. **Use the DisplayPort for 4K.**
- **USB-C video** goes through the USB4 router (NHI `1022:1669`) — no macOS driver. Unusable.
- **USB audio (class-1 / Full-Speed DACs, e.g. ADAM D3V)**: fast looping/stutter on all ports and sample rates. Not fixed by INTx or CPU PM. Use the analog jack or a High-Speed/class-2 DAC.
- **Display power-cycle capture crash**: turning the display off/on repeatedly accumulates WindowServer's full-screen 4K capture surfaces (~570 MB per cycle) until both GPU memory pools refuse, giving a nil texture and a SkyLight `SIGABRT`. It is **not** a hibernation bug and **not** fixed by raising the pool caps — that only postpones it (2 GiB GTT → ~5 cycles, 3 GiB → ~12). **Avoid power-cycling the display**: `sudo pmset -a displaysleep 0`. Full measurements and ruled-out hypotheses: [docs/SLEEP.md](docs/SLEEP.md).
- **Bluetooth** on RTL8852BE: experimental/unreliable on Tahoe.
- No hardware video decode (VCN), no AirDrop/AWDL (Realtek), no USB4 video.
- nullarc is alpha: occasional process SIGKILL / shutdown stalls. Kill switch: `sudo touch /Users/Shared/gpu/phxboot-off && sudo reboot`.

## Advice / recommended choices

- **Display:** connect via the **full-size DisplayPort**, not HDMI, for 4K@60.
- **WiFi:** the stock RTL8852BE **does not work on Tahoe out of the box** — the kext loads, the radio powers on, and a scan returns **zero networks**. The cause is Apple's `IO80211FamilyLegacy` **scan filter blocking non-Apple hardware**, not the card. Two real paths exist: **Intel card + `itlwm` + HeliPort** (public Ethernet API, so no OCLP and SIP stays intact — but no native menu, Continuity or enterprise WiFi), or **stock Realtek + `AirportRTW89` + OCLP legacy stack** (native menu, no purchase, but root-patching breaks SIP). **Caveat on this board:** an Intel AC 3168 (`3168NGW`), though supported and working in another machine, **never enumerated here** while the Realtek does instantly — likely board-level PCIe refclk/`CLKREQ#`/ASPM, so an AX210 is **not a guaranteed fix**. See [docs/WIFI.md](docs/WIFI.md) for the full investigation, including two refuted hypotheses. Ethernet (RTL8125 ×2) is the reliable fallback.
- **Audio:** use the analog jack, or a class-2 USB DAC. Full-speed class-1 USB speakers loop.
- **Sleep:** S4 hibernate works and wakes at unchanged performance. Keep `displaysleep 0` so the display is never power-cycled — that is what triggers the capture-surface crash, not hibernation.
- **BIOS:** set UMA Frame Buffer to **8G** (required for the GPU VRAM pool).

## Install from scratch

See **[docs/INSTALL.md](docs/INSTALL.md)** for the full start-to-finish guide. Summary:

1. **BIOS:** UMA = 8G; disable Secure Boot; boot UEFI.
2. **USB installer:** make a macOS Tahoe installer; copy `EFI/` to the USB ESP.
3. **SMBIOS:** generate `MacPro7,1` serial/MLB/UUID with GenSMBIOS; fill `EFI/OC/config.plist` (placeholders shipped). Set ROM to your ethernet MAC.
4. **Install macOS**, then copy `EFI/` to the disk ESP.
5. **GPU runtime:** install `Library/Extensions/PhxAccel.kext` + rebuild AuxKC (`scripts/kinst.sh`); copy `PhxGPU/` to `/System/Library/CoreServices/CoreTypes.bundle/Contents/Library/PhxGPU` + symlink `/Library/GPUBundles`; install `scripts/` + `LaunchDaemons/`; reboot.
6. **Connect via DisplayPort**, reboot; GPU bring-up runs (`/var/log/phxboot.log`).
7. WiFi/audio/sleep per docs.

## Repo layout

```
EFI/                  OpenCore (sanitized SMBIOS) — boot + kexts + ACPI + drivers
Library/Extensions/   PhxAccel.kext (prebuilt, hibernate-resume + dbuf + VRAM/backlight)
PhxGPU/               (not bundled — download from nullarc v0.4.0 release; see docs/INSTALL.md)
scripts/              GPU bring-up, wake, display, clock, kinst, phxctl, firmware, phxmode, dump-vbios
LaunchDaemons/        local.phxboot / phxdisplay / phxwake / gpuclk / vtdecguard
docs/                 INSTALL.md, NOTES.md, WIFI.md, SLEEP.md (findings + limitations),
                      RADV-FIX.md (the Mesa/RADV crash fix, with patch)
```

## Credits

nullarc (luuumi-dev), QiRanChenk (hibernate-resume, WujieSleepPolicy, MECHREVO reference),
gem12/pcdgck (HDMI/VRAM/backlight fixes), izerok/K8 (vbl-timing/dbuf), AirportRTW (souissiak1),
SimpleHDA (laobamac), Acidanthera (OpenCore/Lilu/VirtualSMC/AppleALC/NVMeFix), trulyspinach (AMD PM).
See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Disclaimer

For research/education. Modifying SMBIOS may violate Apple's EULA. Flashing EFI carries risk; keep a backup.
nullarc is alpha and may panic or corrupt data. No Apple copyrighted files are included.