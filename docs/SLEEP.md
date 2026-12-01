# Sleep / wake on the Chuwi AuBox 8745HS (macOS Tahoe 26.7.3) — everything we know

Status: **S4 hibernate + wake works** (desktop restores). **The remaining crash is a display
power-cycle capture-surface bug in nullarc, not a hibernation bug.** Reliable daily config:
`sudo pmset -a displaysleep 0 disablesleep 1`.

---

## 1. Firmware sleep states
- The firmware exposes **no usable S3** (DSDT `_S3` is renamed `XS3`; forcing S3 cannot wake).
- Only **S4 (hibernate: write RAM image, power off, restore on power button)** works.
- Without an `_S3` object macOS refuses sleep (`kPMPCIUnsupported`); the ACPI rename below fixes that
  (S3 itself is still never used).

## 2. Working S4 recipe (validated)
| Piece | Purpose |
|---|---|
| ACPI patch `XS3_`→`_S3_` (DSDT) | lets macOS initiate sleep |
| `WujieSleepPolicy.kext` (right after Lilu) | force hibernate, never S3; copy `IOHibernateRTCVariables` to NVRAM (PC has no Mac RTC store) |
| OpenCore `HibernateMode=Auto`, `HibernateSkipsPicker=true` | hand keys to boot.efi, skip picker on resume |
| `pmset -a hibernatemode 25 standby 0 autopoweroff 0 powernap 0` | immediate hibernate |
| hibernate-resume **PhxBringup + PhxAccel** (see §3) | hold GPU submissions during sleep, rebind VMID + open wake gate on resume |
| `phxwake` daemon (`local.phxwake`) | on system wake re-run GPU bring-up (~4 s), `phxfb_wake=1`, `nvaccelfb=9`, re-arm dbuf, clock cap |

Result: hibernate → power-button wake → desktop back in ~4 s, Metal 3, 4K@60, vsync on
(`/var/log/phxwake.log`: compute/gfx adopt, `done in 4 s`, frames flowing).

## 3. The kext merge (why stock nullarc freezes on wake)
- Stock `3497d87` PhxAccel **lacks the wake gate** (`debug.phxfb_wake` / `forceWake`) → display freezes on wake.
- Working build = **QiRanChenk `hibernate-resume` branch** (`@d424456`: wake gate + PhxBringup sleep-hold/VMID-resume)
  **merged with**:
  - gem12 VRAM pool `kVramCap=3840`, `kPoolTry{2048,1024,512}` + fixed-backlight-when-no-PWM,
  - izerok/K8 **vbl-timing/dbuf** patch (ported by hand; 6/9 phxfb hunks conflicted with the diverged branch).
- Without K8 dbuf → tearing; without wake gate → frozen display on wake. Both are required.
- Metal plugin: nullarc **v0.4.0** `NVMTLDriver.bundle`+`nvmtl` (ABI VRAM=2/GPUVA=1) matches this PhxAccel.
- `SMCAMDProcessor` must NOT be added (page-faults in `start()` on this board → kernel panic).

## 4. The remaining crash — root cause (refined)
**Trigger = the DISPLAY POWER-CYCLE (off→on), NOT hibernation.**
- Reproduced with **system sleep disabled and the GPU staying on** (display off→on / DarkWake).
- A timer-driven capture/composite pass aborts WindowServer (SIGABRT):
  `CaptureSurfaceMetal::Populate → MetalBacking::CreateCompositeDestination →
   MetalIOSurfaceBacking::PrepareForUse → MetalBacking::AbortWithTextureInfo`.
- I.e. the Metal plugin cannot prepare an IOSurface-backed capture texture after a display power state change.
- **It accumulates:** the first display wake can be clean; repeated off/on cycles build up stale
  capture-surface state and it aborts again. Resuming video (Brave/YouTube) is a common trigger.

## 5. Everything we tried (and outcome)
| Attempt | Outcome |
|---|---|
| `nvaccelfb=9` (resume) on wake | needed for wake, but alone leaves stale surfaces |
| `nvaccelfb=3` (scanout re-deliver mode change) | helps display resume; does NOT stop capture abort |
| `nvaccelfb=4` (open aperture gate) | not the cause; no fix |
| `nvaccelfb=2` (family sweep, re-import all surfaces) | partial; still crashes on later cycles |
| `nvaccel_vm_sticky=1` (keep surface VRAM) | no fix |
| display-wake daemon (refresh on `IODisplayWrangler` power-on) | 1st cycle clean, 2nd+ degrades |
| xHCI INTx (WujieXhciIntx) vs polling | unrelated (that was USB-audio); no effect on this |
| CPU PM / `ryzenidle=1` | unrelated; no effect on this |
| sample rate / port changes | unrelated (USB-audio investigation) |

Conclusion: **userspace sysctl refresh cannot fully restore capture surfaces across display power
cycles.** A real fix must restore/re-import IOSurface capture backing across display power states in
the accelerator kext and/or the Metal plugin (upstream work).

## 6. Reliable configuration (recommended)
Never power-cycle the display:
```bash
sudo pmset -a displaysleep 0 disablesleep 1
```
- Display stays on; no off/on cycle → no capture abort → stable (video included).
- Deep hibernate remains available manually (`pmset sleepnow` after re-enabling), with the known
  post-wake video caveat; a logout/login clears a crashed compositor.

## 7. Recovery / kill switches
- GPU misbehaviour / black screen: `sudo touch /Users/Shared/gpu/phxboot-off && sudo reboot` (firmware FB).
- Boot loop: OpenCore picker → Reset NVRAM, or boot a backup EFI USB.
- Compositor crash: log out / back in (auto-login restores the session).

## 8. Upstream status
- nullarc **PR #49** (phxwake + S4 recipe) + a comment documenting the refined display-power-cycle
  capture root cause. **PR #48** (phxmode + board notes). These give the dev the exact backtrace and
  reproduction (GPU on, display off/on) to implement capture-surface restoration.

## 9. Open questions / next steps for a real fix
- Does the capture abort come from stale BAR1/vidmem phys for capture IOSurfaces after a display cycle,
  or from the Metal plugin caching pre-cycle GPU mappings? (No kernel mapping error is logged; the
  kext ALOG is rate-limited.)
- Would re-committing GPU page-table mappings for *all* live IOSurfaces on display wake (kext side), or
  forcing the plugin to discard/re-import IOSurface textures on display wake, clear it?
- Is the unimplemented capture/readback path (gem12-documented) the same code path as this abort?