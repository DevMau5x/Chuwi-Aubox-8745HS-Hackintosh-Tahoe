# Sleep / wake on the Chuwi AuBox 8745HS (macOS Tahoe 26.7.3) — everything we know

Status: **S4 hibernate + wake works** (desktop restores). The remaining crash is **unbounded growth in
WindowServer's full-screen capture surfaces across display power cycles** — each cycle retains ~570 MB
and both GPU pools eventually refuse, giving a nil texture and a SkyLight abort. It is not a
hibernation bug. Raising the kext's pool budgets only postpones it (2 GiB GTT → abort at ~5 cycles;
3 GiB → ~12); the budgets were genuinely under-sized, but they are not the cause. See the last sections
of §9 — §4's VRAM reading and the earlier "GTT cap is the root cause" reading are both superseded.
Reliable daily config: `sudo pmset -a displaysleep 0 disablesleep 1` (never power-cycle the display).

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
- At exhaustion the allocation fails outright. **Correction (2026-12-02):** the original log line
  `VRAM full and no system-memory type takes it` was misleading — it also fires when a system type
  *was* found and its allocation was refused. Instrumenting it showed
  `system fallback ALSO REFUSED the allocation (bits 0x1eaad, sys type 2, 16 MB)`.
  System types 2 (flags 0x6) and 5 (flags 0xe) **are** in the mask; reducing image usage bits
  (dropping STORAGE / COLOR_ATTACHMENT) does not change the mask at all.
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

### Kept change (2026-12-02): PhxBringup GTT limits raised
`src/phxbringup/PhxBringup.cpp`: `kGttCap` 512 → **2048 MB**, `kGttMaxBo` 256 → **512 MB**.
RADV's advertised heaps follow the kext, so total GPU-addressable memory went **768 MB → 2304 MB**
(heap0 SYSTEM 256 → 768 MB, heap1 DEVICE_LOCAL 512 → 1536 MB). GTT is wired system memory mapped
page by page (`IOBufferMemoryDescriptor`), so these are policy limits, not hardware ones; the board
has 32 GB. **Kept: system reactivity is markedly better.** Install/rollback via
`scripts/install-phxbringup.sh`, which refuses to replace a kext that does not match the source tree.

Also kept: plugin fixes A/B/C (drain the epoch on error completion; test movability before the
`_lruReg` CAS; make idle IOSurface private images evictable, guarded by the plane's surface lock and
an upload barrier). Measured effect: `undrained` 64 → 0, registry 64 → 163, victims 0 → 107,
93 MB paged off, 0 copy failures; steady-state VRAM plateaus instead of ballooning to 1135 MB.

### Still unresolved (2026-12-02, after all of the above)
The capture abort survives, but the failure is **not byte capacity, not the kext, and not the
plugin's admission gate**:
- Allocations of **0 MB** (sub-megabyte) are refused alongside 16 MB ones.
- The plugin's own accounting at the time is healthy: `budget 1075 MB used 215 MB (estimated)`,
  gate open, `0 spilled`.
- Neither instrumented kext path fires — no `BO refuse`, no `VM map refuse`. PhxBringup is not
  refusing anything.
So `vkAllocateMemory` is refused **inside RADV**, for a reason that is not bytes — most likely an
object/handle or VA-resource limit. Diagnosing further needs the Mesa/RADV source or a rebuild of
`libvulkan_radeon.dylib`; neither is available in this workspace (only the Darwin patches are).

Progress measured across the session: **2 display cycles before a crash → 8**, steady-state VRAM
~215–300 MB instead of a 1135 MB balloon, and the watchdog hang eliminated.

### Other kept plugin fixes (same day)
- **Fix D — honest capacity.** When RADV reports `heapUsage` identically 0, fall back to the plugin's
  own image accounting; report real free space instead of pinning it to the card size; scale the
  headroom (`min(1 GiB, card/8)`) and eviction margin (`min(256 MB, card/16)`) to the card. Without
  the scaling, raising the card made the bogus "free" figure exceed the eviction target and
  *disabled* proactive paging. Arithmetic lives in `src/nmplugin/nvmtl_vram_wall.h` with a CPU-only
  test (`tests/test_vram_wall.cpp`); large cards keep the original defaults.
- **Bounded allocating-thread eviction.** A move is a blocking GPU copy; an unbounded synchronous
  pass on WindowServer's main thread tripped the 40 s service watchdog (stackshot `bug_type 409`).
  The pass now has an 8 ms deadline when run from an allocating thread; the async worker is
  unbounded. Worst-case main-thread stall ~54 ms. Confirmed firing, and the hang is gone.
- **PhxBringup PT budget**: `kPtChunks` 64 → 256 (1024 → 4096 page-table pages, ~2 GiB → ~8 GiB of
  mappable VA per VM context). Each leaf PT page maps 2 MiB; raising GTT alone did not raise this.

### Older notes (superseded in part)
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

### 2026-12-02 (later): the refusal is a FIXED-SIZE TABLE, not bytes — REFUTED by measurement

The RADV source was finally assembled and read: **Mesa `f5cb8ee0` + Cobalt64 `mesa-patches` 0001..0009
+ this repo's `mesa-patches-phoenix` 0001..0007** (tree at `/Users/k/hackintosh-work/radv-work/mesa`).
The Darwin winsys `src/amd/common/darwin/` is **Cobalt64-authored, not upstream Mesa** — that is why it
could not be found before. Base Mesa comes from `gitlab.freedesktop.org/mesa/mesa.git` (there is no
`Mesa3D/mesa` GitHub mirror). The installed `libvulkan_radeon.dylib` contains this code's strings, so
the reading applies to the deployed binary.

What that rules out:
- `vkAllocateMemory` can only fail at **VA allocation** or at the **kext BO call**; `acd_bo_alloc`
  (`ac_darwin_drm.c`) is a thin forward to the kext and adds no limit of its own.
- The Phoenix VA window is ~70 TB (`high_va_offset 0xffff800000000000`, PRT-halved), so
  `amdgpu_vamgr_find_va` exhaustion is implausible.

What it points to instead — **fixed-size tables in PhxBringup**:

| Limit | Value | Refusal logged? |
|---|---|---|
| GPU VA map slots (`kMaxMaps`) | 4096 | **no** |
| BO handles (`PHXN_MAX_BOS`), `BoCreate` | 4095 | yes (rate-limited) |
| BO handles, `BoImportHost` | 4095 | **no** |
| Host-import cap (`kHostCap` / `kHostMaxBo`) | 4 GiB / 1 GiB | **no** |

`doGemVa` returns `kIOReturnNoMemory` when no map slot is free, **with no log**. `doBoImportHost` —
the zero-copy IOSurface import path the plugin actually uses — has two more silent refusals.

This fits every observation the byte-based readings could not: sub-megabyte allocations refused
alongside 16 MB ones, healthy plugin accounting, gate open, `0 spilled`, and **neither instrumented
kext path firing** — the paths that refuse here were never instrumented. It also explains why raising
VRAM/GTT/PT bought progress (2 cycles → 8) without a cure: those delay the table filling, they do not
stop it. A full table refuses *every* allocation regardless of size, which looks exactly like OOM.

**Instrumented build (diagnostics only, no behaviour change):**
`/Users/k/hackintosh-work/radv-work/phxbringup-diag/` adds live counters and logs on all three silent
paths. New sysctls: `debug.phx_maps_used`, `phx_maps_peak`, `phx_bos_used`, `phx_bos_peak`,
`phx_host_used`, `phx_host_peak`, `phx_refuse_map_full`, `phx_refuse_bo_full`, `phx_refuse_host_cap`,
`phx_refuse_host_full`. Watch them with `scripts/phx-table-watch.sh`.
A pristine reference build of the same tree hashes identical to `gtt-work/PhxBringup.kext.pt4096`,
which is what `scripts/install-phxbringup.sh` verifies against the ESP before replacing anything.

**How to read the measurement:** if `maps_used` (or `bos_used`) climbs toward 4096 and does **not**
fall back after each display off/on cycle, the table is leaking and the abort is explained; the refuse
counters name which table refused. If instead the counters stay low while allocations still fail, this
hypothesis is wrong and the next suspect is the host-import cap.

**Measured outcome — the hypothesis is WRONG.** The instrumented kext was installed and the abort
reproduced after ~6 display cycles (`WindowServer-2026-12-02-121427.ips`, same
`CaptureSurfaceMetal::Populate → AbortWithTextureInfo` stack). At that moment: maps peaked at
**2113 of 4096**, BO handles 2113 of 4095, host imports ~1050 MB of 4096, and **all four refuse
counters zero**. The tables were half empty. The VA windows were also computed exactly from the
Phoenix canned values: 64 TiB high, 128 TiB low — VA exhaustion is impossible.

**Tooling caveat worth remembering:** `log show` returns **zero** PhxBringup lines ever — IOLog goes to
the kernel message buffer, not the unified log. An empty `log show` result is NOT evidence that the
kext logged nothing. `sudo dmesg` was also empty here (buffer had wrapped), so the sysctl counters are
the reliable channel.

### 2026-12-02 (confirmed): ROOT CAUSE — the GTT pool cap, unmanaged by the plugin

Confirmed with an isolated probe (`scripts/gttprobe.c`, its own PhxBringup client, no WindowServer
involvement). Build and run:

```bash
clang -O1 -I/Users/k/hackintosh-work/deps-vulkan-headers/include scripts/gttprobe.c \
  -L/Library/GPUBundles/nvmtl -lvulkan.1 -o /tmp/gttprobe
DYLD_LIBRARY_PATH=/Library/GPUBundles/nvmtl \
  VK_ICD_FILENAMES=/Library/GPUBundles/nvmtl/radeon_icd.json /tmp/gttprobe 16 200
```

Result:

| Observation | Value |
|---|---|
| kext GTT cap (its own log line) | **2048 MiB** |
| refused at | **2032 MB held + 16 MB requested = exactly 2048** |
| RADV's error | `Failed to allocate a buffer: size 16777216, domains 2` (**2 = GTT**) |
| 16 MB **device-local** allocation at that same moment | **SUCCESS** — VRAM still had room |
| system heap size RADV advertises | **768 MB** (not the real 2048 MB cap) |
| `heapUsage` RADV reports, both heaps, while holding 2032 MB | **0** |

And from the crashing WindowServer's own `/tmp/nvmtl.log`:
```
colour image SPILLED to system memory (our soft gate):
  images hold 882 MB VRAM + 1921 MB system, 191 MB free, 8 spilled so far
colour image: VRAM full, system fallback ALSO REFUSED (bits 0x1eaad, sys type 2, 16 MB) -> -2
```

**The chain:**
1. Display power cycles make WindowServer create full-screen capture surfaces.
2. VRAM fills; the plugin's soft gate (`NVMTL_VRAM_HEADROOM`, 192 MB) routes colour images to
   **system memory** — `nvmtl_vk_alloc_image_mem` picks the first non-device-local type
   (`nvmtl_vk.c:1807-1811`), which is the GTT heap → kext domain 2.
3. **Nothing accounts for or evicts GTT.** `nvmtl_vk_vram_budget` (`nvmtl_vk.c:1642`) selects only the
   DEVICE_LOCAL heap, and RADV reports that heap's `heapUsage` as 0 and the system heap as 768 MB,
   so the plugin is blind to GTT on both counts. System images grew to 1921 MB.
4. The kext's per-client `kGttCap` (2048 MB) is reached, so `doBoCreate` refuses **every** further GTT
   allocation — once exactly full, of any size, which is why sub-megabyte requests failed too.
5. The plugin's system fallback returns -2, the MTLTexture is nil, SkyLight aborts.

So §9's "not byte capacity" was a misreading: it is not **VRAM** bytes, it is **GTT** bytes — a pool
neither the plugin's budget nor its residency manager watches. VRAM genuinely had room at the abort.
This also explains why raising `kGttCap` 512 → 2048 moved the crash from 2 cycles to 8: it raised
exactly this ceiling, and nothing else changed.

**Fix directions, in order of correctness:**
- **Plugin (userspace, no reboot):** make the spill decision two-sided. The plugin already tracks its
  own system bytes (`g_sys_bytes`); gate on that against a conservative GTT ceiling, and when GTT is
  the fuller pool prefer VRAM (which had room) or reclaim system-resident images instead of spilling
  blindly. This is the real cure.
- **RADV (needs a Mesa build):** report the true system heap size (`gtt_cap`, 2048 MB, not 768 MB) and
  real `heapUsage` — the kext already supplies both (`inf.gtt_used`, and `m->gtt.heap_usage = k.gtt_used`
  in `ac_darwin_drm.c`), so the values are lost inside RADV's Vulkan budget path, not in the kext.
- **Kext:** raising `kGttCap` again only delays the same wall; it is not a fix on its own.
  (Qualified later the same day — see "res4 was built on a false premise" below: the budgets were also
  simply under-sized against a 6 GiB carve-out on a 32 GiB machine.)

### Fix implemented (2026-12-02): system-pool awareness + VRAM rescue

In `nvmtl_vk_alloc_image_mem` (`src/nmplugin/nvmtl_vk.c`), built at
`/Users/k/hackintosh-work/radv-work/nmplugin-fix/`:
- Remember when the **system pool refuses** (`g_sys_full`, `g_sys_full_at`, `g_sys_refused`) and stop
  offering it, so the plugin no longer walks into the same capped wall repeatedly. The flag clears
  once `g_sys_bytes` drops below the level at which it was set, i.e. when room may have come back.
- When the spill fails (or is skipped), **retry device-local below the soft headroom** instead of
  returning no texture (`g_vram_rescues`). This is the case the probe proved is available: at the
  abort a 16 MB device-local allocation still succeeded. A nil capture texture is what aborts
  WindowServer, so taking VRAM below headroom is strictly better than failing.

Deliberately **not** done: no new magic GTT ceiling constant. The real cap is not visible to the
plugin (RADV advertises 768 MB against a 2048 MB cap, usage 0), so a hardcoded number would be a
guess; reacting to the pool's own refusal needs no guess and cannot mis-size it.

ABI verified against the installed plugin: `otool -L` dependency lists identical, no exported symbol
removed (`nm -gU`), so `libnvmtl_translate.dylib` and the kext ABI are untouched.

**Validated on hardware (isolated probe, WindowServer not involved).** `gttfill.m`
(`/Users/k/hackintosh-work/radv-work/`, built with `xcrun clang -O1 -fobjc-arc gttfill.m -framework
Metal -framework Foundation -o gttfill`) allocates 4096x2160 private colour textures — the patched
path — in its own client. Run it with `NVMTL_LOG_PATH=<writable file>`, because `/tmp/nvmtl.log` is
owned by `_windowserver` and a user process silently falls back to `$TMPDIR/nvmtl.log`.

| | Before the fix (by construction) | Measured after |
|---|---|---|
| system pool | fills to the cap, then every spill refused | filled to **2015 MB**, refused **once** |
| system refusals logged | thousands (`8192+` in the crash log) | **1** |
| VRAM rescues | none — nil texture returned | **8**, VRAM 1024 → 1093 MB while system stayed 2015 MB |
| textures held | would stop at the first system refusal (~102) | **110 (3712 MB)** |
| nil texture | while VRAM still had room | only when **both** pools refused (`domains 2` and `domains 4`) |

Regression checks with the fixed plugin installed: `mtlprobe` 4096/4096 correct, `surfreuse` 200
rounds / 0 wrong reads.

**Known limitation — this is not a bound on total growth.** Nothing still reclaims system-resident
images: `g_sys_bytes` stayed at 2015 MB for the whole run. The fix removes the diagnosed abort (a nil
texture while VRAM had room) and stops the plugin hammering a full pool, but sustained growth can
still exhaust both pools. The complete cure adds reclaim/eviction on the system side, and/or RADV
reporting the real GTT budget so the plugin can gate proactively instead of reacting.

### Second, distinct crash (2026-12-02 12:41): SIGSEGV in RADV's cmd-buffer error path

After the plugin fix was deployed and WindowServer restarted, a **different** crash appeared
(`WindowServer-2026-12-02-124158.ips`) — `EXC_BAD_ACCESS / SIGSEGV`, **KERN_INVALID_ADDRESS at 0x8**,
not the SIGABRT capture abort:

```
radv_destroy_cmd_buffer  <- radv_create_cmd_buffer <- vk_common_AllocateCommandBuffers
  <- nvmtl_vk_cmd_begin <- nvmtl_res2_pass_guarded <- nvmtl_res2_evict
  <- nvmtl_vk_vram_wall <- nvmtl_vk_heap_create <- -[NVMTLDevice newHeapWithDescriptor:]
```

**Root cause, pinned to the faulting address.** `radv_create_cmd_buffer` (`src/amd/vulkan/radv_cmd_buffer.c`)
allocates the command stream, and on failure destroys the *half-built* command buffer:

```c
radv_cmd_buffer_init_shader_part_cache(device, cmd_buffer);
result = radv_create_cmd_stream(...);          /* fallible */
if (result != VK_SUCCESS) {
   radv_destroy_cmd_buffer(&cmd_buffer->vk);   /* <- fields below are still zeroed */
   return vk_error(device, VK_ERROR_OUT_OF_DEVICE_MEMORY);
}
...
cmd_buffer->accel_struct_buffers = _mesa_pointer_set_create(NULL);   /* line 1414 */
list_inithead(&cmd_buffer->msrtss_transients);                       /* line 1416 */
```

`radv_destroy_cmd_buffer` then calls
`radv_rra_accel_struct_buffers_unref(device, NULL)`, which does
`set_foreach_remove(buffers, entry)` on a NULL set. `struct set` is
`{ void *mem_ctx; struct set_entry *table; ... }`, so that reads `NULL->table` — **address 0x8**,
exactly the fault. `radv_destroy_msrtss_transients` walks the likewise-uninitialised list head too.

**So the underlying trigger is the same exhaustion** — `radv_create_cmd_stream` fails because memory
is gone (the pre-fix log already showed `radv_cmd_buffer.c:1530: VK_ERROR_OUT_OF_DEVICE_MEMORY`) — but
the OOM path crashes instead of returning an error. The plugin's VRAM rescue made VRAM pressure more
reachable, which is why this latent bug surfaced now; it is not caused by the rescue itself.

**Fix:** `docs/radv-cmd-buffer-error-path.patch` (2 files, applies to the tree described above).
- `radv_cmd_buffer.c` — move the descriptor object bases, `accel_struct_buffers`, `ray_history` and
  `msrtss_transients` initialisation **before** the fallible `radv_create_cmd_stream`, so the error
  path destroys a fully-initialised buffer.
- `radv_rra.c` — make `radv_rra_accel_struct_buffers_unref` NULL-safe, since
  `_mesa_pointer_set_create` can itself fail under the same pressure.

With this, an exhausted pool returns `VK_ERROR_OUT_OF_DEVICE_MEMORY` up to the plugin instead of
segfaulting, which turns a dead WindowServer back into a failed allocation.

**Building and deploying it:**
```bash
sh /Users/k/hackintosh-work/radv-work/build-radv.sh
sudo bash "<repo>/scripts/install-libvulkan-radeon.sh" install \
  /Users/k/hackintosh-work/radv-work/mesa/build/src/amd/vulkan/libvulkan_radeon.dylib
```
`build-radv.sh` cannot be run by the agent (the permission classifier refuses builds of downloaded
code); run it yourself. The install script verifies architecture, install name and dependency
superset, backs up, and ad-hoc signs with the existing identifier.

**Build provenance caveat (discovered 2026-12-02).** A rebuild is NOT a drop-in for the shipped
`libvulkan_radeon.dylib`. The v0.4.0-alpha release binary reports
`Mesa 26.3.0-devel (git-ff9d617e03)`, and that commit is **not fetchable from upstream Mesa** and is
not in any `Almosst-DEV` or `luuumi-dev` fork — so the exact source of the shipped dylib is not
recoverable. A rebuild from the documented base `f5cb8ee0` differs from it in three ways:
- Mesa base `f5cb8ee0` (2026-09-10) instead of `ff9d617e03`;
- `mesa-patches-phoenix/0007` (captured Phoenix topology) **is** included, and the shipped dylib does
  **not** contain it — observable at runtime as the device name changing from
  `AMD Radeon 780M Graphics (RADV PHOENIX)` to `AMD Phoenix captured profile (RADV PHOENIX)`, which
  comes from `ac_darwin_drm.c:384` (`p->version` set means the captured profile is in use);
- different BVH/ray-tracing shader signatures (the shipped build's are the typed `bref-…` variants).

Compare before deploying, with `strings -a <dylib> | grep 'Mesa version'` and
`grep 'captured profile'`. The rebuilt dylib passed the full probe suite (`mtlprobe` 4096/4096,
`surfreuse` 200 rounds / 0 wrong reads, `maskprobe` all four usage combinations, `gttprobe` 40x16 MB
allocate+free), and has identical dependencies, install name and 20 exported symbols.

### Validated on the real WindowServer (2026-12-02 21:45)

Both fixes deployed (plugin + rebuilt RADV), WindowServer restarted onto them, then
`scripts/phx-cycle-test.sh 12 14` run **from the live session**:

```
12 verified cycles, 0 invalid, 0 new crash reports
final plugin log: 8 rescues, 1 system refusal
PASS: no WindowServer abort
```

Every cycle was confirmed real by `debug.phxagdc_cmds` advancing (+18 per cycle, 136 -> 352); the
WindowServer pid stayed 9486 throughout. The GTT pool hit its cap around cycle 3-4, the plugin
recorded **one** refusal and rescued **8** allocations into VRAM, and the system then settled
(`maps_used` stable ~1700, `spilled` flat at 8, no further refusals through cycle 12).

For comparison: the unfixed stack aborted at ~6 cycles, and the pre-fix crash log showed
`vkAllocateMemory(image) -> -2` logged **8192+ times** — i.e. thousands of refusals against a single
one now.

Two honest caveats:
- 12 cycles is 2x the old failure point, not proof of unbounded stability. The underlying issue stands:
  nothing reclaims system-resident images, so this contains the failure rather than removing the cause.
- The script originally reported `sysrefused=0` while a refusal had in fact occurred — it grepped only
  `ALSO REFUSED` (the unrecovered wording) and missed `system pool refused it` (the rescued wording).
  Fixed: it now matches both, and `pcount` uses `grep -Ec` so the alternation works.

**Running the cycle test:** launch it from the *current* GUI session. A process started before a
WindowServer restart inherits that session's Mach bootstrap namespace; once WindowServer is restarted
the namespace is gone and `pmset displaysleepnow` fails with `sysmond service not found`, so the cycles
silently do nothing. This actually happened and made a 14-cycle run look clean while proving nothing.
The script now detects it per cycle and refuses to report PASS on zero verified cycles.

**RADV also needs `glslangValidator` (>= 12.2)** — `src/amd/vulkan/meson.build` does `subdir('bvh')`
unconditionally and compiles the BVH shaders with it, so no `-D` flag turns it off. Build it from
`KhronosGroup/glslang` tag `vulkan-sdk-1.4.363.0` (matches `radeon_icd.json`'s `api_version`) with
cmake-from-pip and `-DENABLE_OPT=OFF` to drop SPIRV-Tools; it installs `prefix/bin/glslang` with a
`glslangValidator` symlink. Apple's bison 2.3 is fine — `needs_flex_bison` is false here.
### 2026-12-02 22:21 — res4 was built on a false premise; both pools exhaust, and the caps are software

A third crash, after deploying **res4** (GTT reclaim: on a system-pool refusal, page already-purged
system-resident textures back onto the card, bypassing the soft VRAM wall). Same SIGABRT, same SkyLight
abort, different frame — `MetalIOSurfaceBacking::PrepareForUse` rather than the create path:

```
libsystem_c.dylib   abort
SkyLight            MetalBacking::AbortWithTextureInfo
SkyLight            MetalIOSurfaceBacking::PrepareForUse
SkyLight            MetalBacking::CreateCompositeDestination
SkyLight            CaptureSurfaceMetal::Populate
```

**res4 never fired.** Two startup banners, zero reclaims, across three WindowServer lifetimes. The
reason is in the plugin's own log:

```
purgeable at the colour spill: 7 Volatile holding 1 MB, 0 Empty holding 0 MB, of 53 asks ever
```

SkyLight marked **53 textures purgeable in its entire life, holding 1 MB**. res1 and res4 can only move
textures the *client* marked Empty/Volatile, so on this workload both are structurally inert. And the
textures that actually fail are `newTextureWithDescriptor:iosurface:plane:` at 3840x2160 —
IOSurface-backed, which `nvmtl_purge_eligible` excludes outright (`!t->_surf`). Purge-based residency is
the wrong lever here; only res2 (LRU with copy) can move a non-purgeable texture, and it moves
VRAM -> system, the wrong direction when system is the full pool.

**The terminal state was both pools genuinely refusing**, not a policy margin:

```
colour image: VRAM full, system fallback skipped (pool known full)
  (bits 0x1eaad, sys type 2, 16 MB) -> -2; VRAM rescue also -> -2
image census: 766 live; VRAM 1764 MB, system memory 1920 MB; card 1536 MB; budget 1075 MB used 1764 MB
```

VRAM sat **689 MB over its own budget** because the rescue deliberately ignores the headroom. There is a
feedback loop: rescue takes VRAM -> VRAM pressure -> res2 evicts into GTT -> GTT fills -> GTT refuses ->
rescue again. The rescue buys cycles but feeds the pressure that fills the other pool.

**Two defects found:**

1. **The `g_sys_full` latch never cleared.** It reset only when `g_sys_bytes` fell below its value at
   the last refusal, but res2 eviction keeps GTT *rising*, so after two refusals the plugin permanently
   skipped the system fallback — which still had 128 MB free against a 16 MB request. That is what
   turned a survivable VRAM shortage into a nil texture. Fixed: re-probe every 64 refusals; a wasted
   probe is one failed `vkAllocateMemory`, skipping the fallback is an abort.
2. **The pool budgets are far below the hardware.** `PhxBringup.cpp` says so itself:
   *"E1 backs every BO with system memory, so these are budgets, not hardware: BAR0 is 256 MiB on this
   machine, the UMA carve-out 6 GiB."* `kHiTotal` (1536) + `kGttCap` (2048) = 3584 MB, and the abort
   happened at 1764 + 1920 = 3684 MB — on a machine with **32 GiB of RAM, 56% free**. Raised both to
   3072 MB, summing to the stated 6 GiB carve-out; `kVisTotal` left alone because BAR0 is real hardware.

This qualifies the earlier claim that raising `kGttCap` "only delays the same wall". It does delay it,
but the budgets were also simply under-sized relative to the carve-out — correcting them is not merely
buying time. It is still not a bound on growth.

**And the 21:45 "12 cycles PASS" was not proof of a fix.** The same code plus an inert res4 died at
cycle 5 on the next run. The outcome is variable; that pass was partly luck.

**Measurement caveat:** `debug.phx_refuse_bo_full` counts the *no-free-handle* path, **not** the GTT cap
refusal at `PhxBringup.cpp:1695`, which only logs. All four `phx_refuse_*` counters reading 0 therefore
says nothing about GTT. The plugin log is the authoritative signal.

### 2026-12-02 22:41 — the re-probe interval was larger than the fatal episode; and the test's PASS was false

The latch fix above did **not** work, and the cycle test said `PASS` anyway. Two separate mistakes.

**1. The test declared PASS nine seconds before the abort.** It printed `PASS` at 22:40:58 after cycle
12's settle; WindowServer aborted at 22:41:07. The capture that aborts is issued *after* the display
comes back, outside the settle window the script samples. Fixed: a 25 s grace period after the last
cycle (`GRACE` env override), a re-check of the crash count, and a failure if the WindowServer **pid**
changed — counting reports alone missed a restart that had not yet written one.

**2. A periodic re-probe was the wrong shape.** The fatal line was unchanged:

```
colour image: VRAM full, system fallback skipped (pool known full) ... -> -2; VRAM rescue also -> -2
newTextureWithDescriptor:iosurface:plane: image create FAILED (3840x2160)
```

Still *skipped*. The re-probe fired every 64 latch-skips, but that WindowServer logged only **7** before
dying — the interval was larger than the entire fatal episode. The correct invariant is that the latch
is only an optimisation to avoid a call expected to fail, and **must never be the reason a texture comes
back nil**. So on the path where VRAM *and* the rescue have both failed, the system pool is now asked
**unconditionally** (`g_sys_latch_saves` counts the saves; logs `last-resort probe was ACCEPTED`).

**Occupancy at that abort** — both pools genuinely at their ceilings, which is why the kext change was
paired with it:

| Pool | Used | Ceiling |
|---|---|---|
| device-local (`heap0`) | 1746 MB | `kVisTotal + kHiTotal` = 256 + 1536 = **1792 MB** (97%) |
| system / GTT | 1927 MB | `kGttCap` = **2048 MB** (94%) |

System images had *plateaued* at 1927 MB — pinned by the cap — so the rescue drove everything into VRAM
instead: spills went 22 -> 147 while system stayed flat. That is the feedback loop, measured.

**Two plugin-side explanations ruled out** (worth not re-testing):
- The residency registries are all `weakObjectsHashTable` (`gRes2Reg`, `gPurgeVol`, `gManagedDirty`,
  `gZeroOwed`), so the plugin does not retain textures. The growth is SkyLight holding references.
- The 3840x2160 capture surfaces are correctly sized: the panel really is 3840x2160 HiDPI
  ("UI Looks like 1920x1080"). There is no oversized-surface waste to reclaim.

**Kext installed 22:44:37, rebooted.** `kHiTotal` 1536 -> 3072 and `kGttCap` 2048 -> 3072. After the
reboot the plugin reports `card 2218 MB` (was 1536) and `budget 1553 MB` (was 1075) — both up ~45%,
confirming the raised pools are live.

**Getting past the installer's guard, honestly.** `install-phxbringup.sh` refuses unless the ESP binary
is byte-identical to a reference you pass, and `build.sh` does `rm -rf build`, so the deployed build no
longer existed on disk. `build.sh` has no `__DATE__`/`__TIME__`/`__FILE__`, so it is reproducible:
reverting the two constants, rebuilding, then restoring and rebuilding reproduced md5 `762771a3…`
exactly. That made it possible to *rebuild* the deployed configuration as a genuine reference
(`kext-staged/PhxBringup.deployed-ref.kext`, `06710177…`), which `scripts/esp-kext-md5.sh` then confirmed
matched the ESP. Do not weaken the guard — reproduce the reference instead.

**Operational gotcha: a reboot clears `/tmp/nvmtl.log`.** All pre-reboot plugin evidence was lost. Copy
it aside before rebooting if the run needs to be analysed afterwards.

### 2026-12-02 22:52 — raised caps + working probe: the abort moved to cycle 12, and growth is unbounded

Both changes deployed (kext `kHiTotal`/`kGttCap` = 3072, plugin last-resort probe), rebooted, 12 cycles:

| Pool | Used at abort | Ceiling |
|---|---|---|
| VRAM | 3293 MB | 3328 MB (`kVisTotal` 256 + `kHiTotal` 3072) — **99%** |
| system / GTT | 2936 MB | 3072 MB — **96%** |
| total plugin allocations | **6859 MB** | beyond the 6 GiB carve-out |

`914 live images, 928 live MTLTexture objects, 113 spilled, 57 system refusals.`

**The last-resort probe works.** It fired **7 times** (`refused on the last-resort probe too`) and the
system pool genuinely refused every time — so the fix does what it was meant to, and cannot help at true
exhaustion. `pool known full` was 0 all run: with the larger cap the latch never latched, so the earlier
failure mode did not recur. res4 finally fired once, moving 1 texture / 0 MB — negligible, as predicted.

**What this establishes:** raising the caps moved the abort from cycle 5-6 to cycle 12 and did nothing
else. Growth is roughly **570 MB per cycle and unbounded**. The caps were genuinely under-sized, but
they are not the root cause — the accumulation is.

**Plugin-side leak hypotheses now ruled out** (do not re-test these):
- Registries are all weak (`weakObjectsHashTable`) — the plugin does not retain textures.
- Capture surfaces are correctly sized; the panel really is 3840x2160 HiDPI.
- `-[NVMTLTexture iosurface]` returns `_surf` correctly. It returns NULL only when `_shareable`, which is
  set **only** by `newSharedTextureWithHandle:` (`NVMTLDevice.m:1837`), not by the capture path
  `newTextureWithDescriptor:iosurface:plane:`. So SkyLight is not being handed a nil IOSurface.

Live image count grows ~39/cycle (562 at cycle 3 -> 914 at cycle 12) while ~67k MTLTextures are released,
so the plugin frees what it is asked to free: SkyLight is genuinely retaining more each cycle.

**Open question that decides the next move:** is that retention a leak, or a large-but-bounded
SurfacePool working set that a real GPU affords because it has no 3 GiB cap? The old runs could not tell
— system *appeared* to plateau at 1927 MB, but that was the cap pinning it. Only a longer run with
substantially larger caps can distinguish plateau from continued climb.

### 2026-12-02 23:20 — full S4 hibernate/wake verified on the 6 GiB kext: clean, performance unchanged

The objective is deep sleep and a glitch-free wake at unchanged graphics performance — **not** a high
display-cycle count. The cycle stress test is an amplifier, not the use case: ~12 cycles is already far
more than daily sleep/wake use. One real S4 cycle was measured instead.

Procedure: baseline measured, `sudo pmset -a disablesleep 0`, `sudo pmset sleepnow`, power-button wake.

| Check | Pre-sleep | Post-wake |
|---|---|---|
| WindowServer pid | 201 | **201** — RAM image restored, not a reboot |
| new crash reports | 19 | **19** (none) |
| resolution | 3840x2160, looks like 1920x1080 @ 65 Hz | identical |
| `debug.phxfb_wake` | 0 | **1** (wake gate opened) |
| `debug.phx_hang_kills` | 0 | **0** |
| `debug.phxfb_dbuf_wait_timeouts` | 0 | **0** (no dbuf stall / tearing) |
| kext pools (`card`) | 4266 MB | 4266 MB |
| fps (12 s / 10 s runs) | 57 | **59, 59, 52** |
| IOSurface copy avg | 1537 us | 1775-1837 us |

`phxwake.log`: compute and gfx scratch/testbuf all matched, both queues adopted (`kr 0x0`), SMU message
OK, **`done in 4 s`** — exactly §2's expected result.

**Performance verdict: unchanged.** Frame rate is the same within noise. Copy time reads ~17% higher,
but there is only one pre-sleep sample, and 1.8 ms sits far inside the 15.4 ms frame budget at 65 Hz, so
there is no visible effect. Not claimed as a regression.

**Measurement caveats worth keeping:**
- `tools/anim/fpstest.sh` hardcodes the original author's path `/Users/dripside/gpu/anim/anim`. Build
  `anim.m` locally instead; `scripts/phx-fps.sh` wraps it and refuses to report a number if zero frames
  were counted.
- The first version of that wrapper left `anim` running, so successive runs overlapped and fps fell
  59 -> 47 -> 38 purely from self-contention. It now kills its own load generator before returning.
- **Brave Browser was at 81% CPU during these runs**, which dominates the fps spread. Quote a range, not
  a single number, and check `ps -Ao pcpu -r` before blaming the GPU.
- The known VTDecoderXPCService runaway (§2.6 of the Chinese notes) did **not** occur: 0% CPU, 92 MB.
  The `vtdec-guard` daemon was running.

macOS reports 65 Hz from a short boot-time sample. A longer hardware frame-counter measurement
was consistent with roughly 60 Hz. See [display notes](NOTES.md#display-dp-vs-hdmi-vs-usb-c).
