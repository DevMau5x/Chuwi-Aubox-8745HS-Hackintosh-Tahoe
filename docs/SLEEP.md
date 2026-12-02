# Sleep / wake on the Chuwi AuBox 8745HS (macOS Tahoe 26.7.3) — everything we know

Status: **S4 hibernate + wake works** (desktop restores). **The remaining crash is a display
power-cycle VRAM-exhaustion bug in nullarc, not a hibernation bug** — full-screen capture surfaces
fill the pool and the capture texture allocation fails (see §4). Reliable daily config:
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

## 4. The remaining crash — root cause (refined 2026-12-02: VRAM exhaustion, NOT stale surfaces)
**Trigger = the DISPLAY POWER-CYCLE (off→on), NOT hibernation.**
- Reproduced with **system sleep disabled and the GPU staying on** (display off→on / DarkWake).
- A capture pass aborts WindowServer (SIGABRT) in the **window-list capture** path:
  `WS::Capture::create_iosurface_for_window_list → CaptureSurfaceMetal::Populate →
   MetalBacking::CreateCompositeDestination → MetalIOSurfaceBacking::PrepareForUse →
   MetalBacking::AbortWithTextureInfo`.

**The surfaces are not stale — they fail to ALLOCATE.** Evidence from the 2026-12-02 00:46:23 crash
(nullarc plugin updated to upstream `2d6597fe`; the abort was unchanged):

| | VRAM images | total plugin allocations | spilled |
|---|---|---|---|
| Healthy steady state | 84–94 MB | 618 MB | 0 |
| Just before the abort | **1135–1177 MB** | **1676 MB** | 8 |

The kext pool is **1792 MB** (`VRAM 256 MiB visible + 1536 MiB hi`), so 1676 MB is ~94 % full.
- Display sleep/wake makes WindowServer create **full-screen capture surfaces** — the failed
  allocations are literally `image create FAILED (1920x1080)` and `(3840x2160)`.
- Live image count grew only 367→546 (+48 %) while VRAM grew **13.5×**: a few full-screen surfaces,
  retained, are what exhausts the pool.
- At exhaustion: `vk: colour image: VRAM full and no system-memory type takes it (bits 0x1eaad)`.
  The IOSurface memory-type mask offers **no non-device-local fallback**, so creation fails outright
  rather than spilling to system RAM.
- CoreAnimation then logs `Failed to allocate MTLTexture from IOSurface 0x8b/0x8a/0x89`, retrying
  every ~40 ms for ~23 s, and SkyLight aborts on the invalid capture texture.

**Why residency/eviction does not rescue it:**
- RADV reports a **512 MB** device-local heap and **`heapUsage` always 0**, so
  `nvmtl_vk_vram_free_now()` keeps reporting "512 MB free" no matter how much is really used —
  the residency manager is blind to actual consumption.
- The plugin's VRAM defaults are sized for a large discrete GPU:
  `NVMTL_VRAM_HEADROOM_DEFAULT = 1024 MB`, `NVMTL_VRAM_NONIMAGE = 2655 MB`. Both exceed the
  512 MB reported card, so the working-set computation degenerates (`room = 0`).
- At the critical moment: `registry 64` (of 546 live images), `victims left 0 of 0`, `undrained 64`
  — almost nothing is registered for eviction, and what is registered is pinned on an undrained epoch.

This supersedes the earlier "stale capture-surface state accumulates" reading, and explains why
`nvaccelfb=2/3/4` and `nvaccel_vm_sticky` never helped: re-importing surfaces does nothing about
exhaustion.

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
| **Metal plugin updated to upstream `2d6597fe`** (2026-12-02) | built, ABI-verified, installed; compute/render/600-round surface-reuse all pass. **Abort unchanged** — the IOSurface cache-key/pruning + `isDrawable` fixes do not address it (see §4) |
| `NVMTL_VRAM_HEADROOM_MB` / `RES2_MARGIN_MB` / `NO_SURFACE_HOST` | **ruled out by reading the code, not tried**: lowering headroom switches eviction off (target falls below the pinned `free_now`); more margin cannot create victims; `NO_SURFACE_HOST` disables the zero-copy import that keeps surfaces out of VRAM |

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
- nullarc **PR #49** (phxwake + S4 recipe). Two comments: the original display-power-cycle report, and
  a **correction (2026-12-02)** giving the VRAM-exhaustion root cause with the accounting tables, the
  eviction failure, the env knobs ruled out, and suggested fix directions.
  <https://github.com/luuumi-dev/nullarc/pull/49#issuecomment-7330132880>
- **PR #48** (phxmode + board notes). Both still open, no maintainer reply yet.
- Upstream main is at `2d6597fe` (2026-11-28); no binary release newer than v0.4.0-alpha.

## 9. Open questions / next steps for a real fix
The target is now **VRAM capacity accounting and eviction**, not IOSurface re-import.
- **Cheap, config-only experiment (untested):** the plugin reads `NVMTL_*` knobs from
  `/Library/GPUBundles/nvmtl/nvrm610.conf`, and **the environment wins over the conf** — so a knob can
  be trialled in a single disposable process without touching WindowServer. Candidates:
  `NVMTL_VRAM_HEADROOM_MB` and `NVMTL_VRAM_WS_NONIMAGE_MB` (defaults 1024 MB / 2655 MB are absurd
  against a 512 MB reported card), and `NVMTL_RES2_MARGIN_MB` / `NVMTL_RES2_COLD` to make eviction
  find victims earlier.
- **Real fix (upstream):** make the plugin's VRAM budget reflect the actual pool (1792 MB) instead of
  RADV's 512 MB device-local heap with `heapUsage` pinned at 0. Either RADV should report real
  `heapBudget`/`heapUsage`, or the plugin should fall back to its own allocation accounting when the
  reported usage is identically zero.
- Why are only ~64 of ~546 live images in the residency registry, and why were all 64 `undrained`
  at the moment of failure? Full-screen capture surfaces appear to be unevictable.
- Should the IOSurface memory-type mask (`0x1eaad`) include a non-device-local type so an exhausted
  pool spills to system RAM instead of failing the texture outright? That alone would likely turn
  this abort into a slow frame.
- Is the unimplemented capture/readback path (gem12-documented) the same code path as this abort?
  `screencapture` fails on this board ("could not create image from display"), which is the same
  `create_iosurface_for_window_list` path.