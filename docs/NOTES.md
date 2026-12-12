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
- The EFI bundles [PhxBringup build 47](VCN.md) with 6144 MiB each for RADV high VRAM and GTT.
  The separate PhxAccel surface pool uses the 3840 MiB limit above.
- BIOS UMA must be 8G or the 2 GB contiguous pool fails and drops to 512 MB.

## Display: DP vs HDMI vs USB-C
- **Full-size DisplayPort** is wired directly to the APU. PhxAMDFB adopts the 3840×2160 mode
  selected by the firmware and exposes one hardware mode. macOS offers HiDPI at that timing.
  macOS reports 65 Hz from a short boot-time frame-counter sample (13 frames in 200.845 ms).
  A 60 Hz signal can also produce 13 counts in that interval, depending on the sample phase.
  A longer hardware-counter sample counted 182 frames over approximately three seconds, consistent
  with a roughly 60 Hz signal. No higher-refresh 4K mode was available to select.
- **HDMI**: firmware GOP runs it at HDMI 1.4 rates (~300 MHz, width ≤1920). Forcing 3840x2160 or
  2560x1440 in OpenCore falls back to 800x600. A runtime HDMI 2.0 (SCDC) modeset was attempted
  (`scripts/phxmode`): DAL DMUB + VBIOS (from ACPI VFCT) load fine and SCDC is accepted, but the HDMI
  sink is on a **different DDC line** than the reference desktop, so EDID/SCDC reads/writes don't land
  and the modeset blacks out. Not resolved; use DP.
- **USB-C video**: macOS still exposed one framebuffer and one display after connecting a second
  monitor to USB-C while the DisplayPort monitor stayed connected. CHUWI lists two separate
  video-capable Type-C ports, full-featured USB-C and USB4. The AuBox VBIOS has two DP paths
  with the USB-C encoder capability flag. Its connector records identify them as DDC IDs
  `0x92` and `0x93`, with HPD pin IDs 3 and 4. On this unit, unplugging only the tested USB-C
  monitor deasserted GPU HPD3 (`0x53ec`), while HPD1 (`0x53dc`) remained asserted for the
  full-size DisplayPort monitor. A probe of AUX3/DDC4 read DP 1.2 capabilities (HBR, up to four lanes)
  and a checksum-valid EDID identifying the ARZOPA monitor. The base EDID advertises 1920×1080 at
  60 Hz and 144 Hz. An AuBox-specific DMUB test trained two lanes and four lanes at HBR over
  the tested cable. The spare display pipe produced visible 1080p test patterns at 60 Hz
  and 144 Hz while the primary DisplayPort output was active.
  [CHUWI specifications](https://www.chuwi.com/product/items/chuwi-aubox-8745/specs.html),
  [AMD ATOM table definitions in Linux](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/include/atomfirmware.h).
- **USB-C-only boot**: with full-size DisplayPort disconnected at restart, the existing EFI
  produced a visible macOS desktop over USB-C. OTG0's blanking and totals measured a 1920×1080
  active image in a 2200×1125 timing at 60 Hz. PhxAMDFB published the firmware console buffer as
  the sole 2560×1600 desktop mode, and the GPU's scanout pitch was 2560 pixels. With
  `UEFI/Output/Resolution=1920x1080`, a second USB-C-only boot verified a 1920×1080 desktop
  and 60 Hz framebuffer timing.
- **Extended desktop experiment**: the AuBox second-framebuffer port presented an independent
  ARZOPA desktop over USB-C at 1920×1080 at 60 Hz and 144 Hz, alongside the AOC at 3840×2160
  at 60 Hz.
  The experimental framebuffer was armed for one boot. A manual command set the USB-C link
  and timing after login.
- **Arming the second framebuffer from OpenCore**: PhxAMDFB publishes head 1 only when NVRAM
  `phxfb-usbc-test` is set, and `takeBootArming` removes the variable and commits NVRAM as it
  takes it — one boot per arming, so a boot that panics after that point comes back without it.
  `EFI/OC/config.plist` now carries the variable in `NVRAM/Add` under the Apple boot GUID
  `7C436110-AB2A-4BBB-A880-FE41995C9F82`, which OpenCore writes before boot.efi runs, so it is
  present again on every boot and the menu is meant to survive a restart. Add the same key to an
  installed EFI with
  [`install-usbc-framebuffer-arming.sh`](../scripts/install-usbc-framebuffer-arming.sh)
  (`--remove` reverses it). **Not yet confirmed on a boot here**: after restarting,
  `ioreg -rc PhxAMDFB -d1` should list `PhxFBHead` 0 and 1, and `fb1cfg show` should answer.
  This leaves the existing fail-safe intact: head 1 is created by head 0's start, which still
  requires `phxfb-boot`, and `phxfb-boot` is deliberately kept out of `NVRAM/Add` —
  [`phxboot.sh`](../scripts/phxboot.sh) arms it only after a good boot. `sudo nvram -d phxfb-boot`
  then a restart is a one-boot escape to the firmware framebuffer without editing the EFI.
- [`phx-display-probe.sh`](../scripts/phx-display-probe.sh) reports the macOS and PhxAMDFB modes.
  Run it in Terminal with `--hardware` to read the GPU's HPD status and sample the OTG0 frame
  counter for three seconds. Compare with the USB-C display unplugged and plugged in while the
  DisplayPort monitor stays connected. This uses the installed PhxBringup diagnostic and requires
  administrator authentication.
- A nullarc fork demonstrated USB-C DP Alt Mode on a MECHREVO laptop with the same 8745HS.
  It trains the DisplayPort link and publishes a second framebuffer. Its implementation uses
  GPU HPD2 (`0x53e4`). Porting it to the tested AuBox port requires adapting the AUX and
  transmitter routing for the HPD3 path alongside the second framebuffer.
  [nullarc issue #27](https://github.com/luuumi-dev/nullarc/issues/27).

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
- `AMDRyzenCPUPowerManagement` 0.7.2 was re-enabled with `ryzenidle=1` omitted. The kext loaded
  and matched the CPU on the reference AuBox. Earlier, the kext with `ryzenidle=1` caused issues
  and gave no USB-audio benefit. The separate `SMCAMDProcessor` plugin previously panicked in `start()`.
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
