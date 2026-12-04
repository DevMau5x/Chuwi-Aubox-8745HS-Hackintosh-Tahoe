# Technical notes & findings (Chuwi AuBox 8745HS, Tahoe 26.7.3)

What we tried, what worked, and why — so you don't repeat the dead ends.

## Hardware

| Component | Configuration |
| --- | --- |
| CPU | Ryzen 7 8745HS, 8 cores / 16 threads, Zen 4 Hawk Point |
| GPU | Radeon 780M RDNA3, PCI `1002:1900` rev b3 |
| Wireless | Realtek RTL8852BE, PCI `10ec:b852` |
| Ethernet | Two Realtek RTL8125 2.5 GbE ports |
| Audio | Conexant `14f1:1f87` on AMD HDA `1022:15e3`, plus GPU audio `1002:1640` |
| Display ports | Full-size DisplayPort, HDMI, two USB-C ports |
| Boot configuration | 8 GB UMA, `MacPro7,1` SMBIOS |

## GPU acceleration (nullarc)
- Stock nullarc release lacks the HDMI-only mini-PC fixes. Working PhxAccel = QiRanChenk
  `hibernate-resume` branch (wake gate `phxfb_wake`/`forceWake`, PhxBringup sleep-hold/VMID-resume)
  **merged with** gem12 VRAM pool (`kVramCap=3840`, `kPoolTry{2048,1024,512}`) + fixed-backlight,
  **and** the izerok/K8 vbl-timing/dbuf patch (ported by hand; 6/9 phxfb hunks conflicted).
- Without the K8 dbuf patch: horizontal tearing. Without the wake gate: display freezes on wake.
- Metal plugin: nullarc **v0.4.0** `NVMTLDriver.bundle` + `nvmtl` (ABI VRAM=2/GPUVA=1) matches this PhxAccel.
- `PhxBringup` (EFI) must be the ptfix/hibernate-resume build (kHiTotal 3840M) to match the VRAM pool.
- BIOS UMA must be 8G or the 2 GB contiguous pool fails and drops to 512 MB.

## Display: DP vs HDMI vs USB-C
- **Full-size DisplayPort** is wired direct to the APU: firmware GOP lights **3840x2160@60**, PhxAMDFB
  adopts it, macOS offers HiDPI. This is the reliable 4K path.
- **HDMI**: firmware GOP runs it at HDMI 1.4 rates (~300 MHz, width ≤1920). Forcing 3840x2160 or
  2560x1440 in OpenCore falls back to 800x600. A runtime HDMI 2.0 (SCDC) modeset was attempted
  (`scripts/phxmode`): DAL DMUB + VBIOS (from ACPI VFCT) load fine and SCDC is accepted, but the HDMI
  sink is on a **different DDC line** than the reference desktop, so EDID/SCDC reads/writes don't land
  and the modeset blacks out. Not resolved; use DP.
- **USB-C**: behind the USB4 router (NHI `1022:1669`), no macOS driver → no video.

## Sleep / wake (S4)
- Firmware has no usable S3 (`_S3` renamed `XS3`); only S4 hibernate. Recipe: ACPI `XS3_`→`_S3_`,
  `WujieSleepPolicy.kext`, OC `HibernateMode=Auto`+`HibernateSkipsPicker`, `pmset hibernatemode 25 ...`,
  hibernate-resume kexts, `phxwake` daemon. Wake restores the desktop in ~4 s.
- **Post-wake video crash — trigger is the DISPLAY POWER-CYCLE, not hibernation.** Reproduces even with
  system sleep disabled and the GPU on (display off→on / DarkWake). A timer-driven capture pass SIGABRTs
  WindowServer (`CaptureSurfaceMetal::Populate → MetalIOSurfaceBacking::PrepareForUse →
  MetalBacking::AbortWithTextureInfo`). Tried `nvaccelfb=3` (scanout), `=4` (aperture), `=2` (family sweep),
  `nvaccel_vm_sticky=1`, and a display-wake daemon refresh: first display wake can be clean, but stale
  capture-surface state accumulates across repeated display power-cycles and it crashes again. Userspace
  cannot fully restore it; needs kext/Metal-plugin capture-surface restoration across display power states.
  **Reliable workaround: never power-cycle the display** — `sudo pmset -a displaysleep 0 disablesleep 1`.

## USB audio (class-1 / Full-Speed DACs)
- The test device enumerates Full-Speed (12 Mbps, bcdUSB 1.1), class-1 isochronous. Symptom: fast mini-loop.
- Ruled out: xHCI interrupt mode (WujieXhciIntx INTx vs PhxXhciKick polling), CPU idle/PM
  (AMDRyzenCPUPowerManagement + ryzenidle=1), sample rate (44.1/48k), port/controller (USB-C and USB-A).
- **The loop also stalls VIDEO playback system-wide** whenever the USB audio device is the default output
  (macOS auto-selects it on plug-in). Video pauses/resyncs a few times a second and looks like a
  GPU fault. Measured: 107 stream starts / 2 min on USB audio, 0 in 25 s after switching to analog.
  **Check the default output device before debugging video stutter.**
- BIOS avenue mostly exhausted — see [USB-C-BIOS-TESTS.md](USB-C-BIOS-TESTS.md). Global C-state
  Control = Disabled tested 2026-12-04: **no effect** (141/s vs 137/s baseline), reverted. This
  BIOS's FCH USB page has only controller/port enables — **no PHY power-down or clock gating**.
  Remaining concrete knob: **USB4 RT1 Router Enable = Disabled** (RT0 is already off), mainly
  as a USB-C DisplayPort test.
- Confirmed working on 2026-12-04: direct Chuwi USB-A → USB-C audio, the Apple Keyboard
  Hub, and the analog jack (HDA). See [USB-AUDIO.md](USB-AUDIO.md#10-working-connections-and-usb-c-file-transfers).
- **See [USB-AUDIO.md](USB-AUDIO.md)** (2026-12-04) for the full investigation: the loop is a
  `usbaudiod` watchdog restart cycle at ~5 Hz; only ~136 of ~1000 expected isochronous transfers/s
  actually happen; the in-kernel driver (`usbaudio_useKEXT=1`) loops too, so the fault is below both
  audio drivers. Also documents the four injectable override keys and the OpenCore `boot-args` trap.
- **Do NOT set `wujiexhci=0` (native MSI)** — tested 2026-12-03, it destabilises the machine (GPU
  bring-up hung and latched itself off). Keep `wujiexhci=1`.

## CPU / power
- `AMDRyzenCPUPowerManagement` + `ryzenidle=1` tested then **REMOVED** (no USB-audio benefit, caused
  issues; dummy PM is stable). **Do NOT add `SMCAMDProcessor`** — page-faults in `start()` (kernel panic).
- Benchmark (idle, 400M-iter sqrt loop): baseline single ~2.77 s / 16-thread ~2.87 s; with PM kext
  single ~2.95 s / 16-thread ~2.81 s → within run variance, no regression. (A run during YouTube
  playback showed ~13% slower — that was video load, not the kext.)

## WiFi / BT
- RTL8852BE via AirportRTW (native Tahoe) is **unreliable here**: loads but scan/association fail
  (upstream #16/#17, -3905). Direct association also flaky. BT experimental.
  **Recommend swapping to Intel AX210/AX200** (AirportItlwm + Intel BT kexts); avoid AX211/AX201 (CNVio2).
  See [WIFI.md](WIFI.md). Ethernet RTL8125 is the reliable fallback.

## SMBIOS
- `MacPro7,1` works (with RestrictEvents for the CPU name). MacBookPro16,1 also validated earlier.
  Avoid iMacPro1,1-style dGPU assumptions if you change model; keep the nullarc-verified set.

## Upstream contributions
- nullarc PR #48 (phxmode runtime modeset + AuBox board notes) and #49 (phxwake + S4 recipe +
  post-wake limitation). These document the gaps for upstream fixes.
