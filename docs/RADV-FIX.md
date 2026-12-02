# Fixing RADV on the Chuwi AuBox 8745HS (Radeon 780M / Phoenix gfx1103)

What was actually wrong in Mesa's RADV driver, how it was found, and how to reproduce the fix.

For the *separate* problem of WindowServer aborting after display power cycles, see
[SLEEP.md](SLEEP.md) — that one is **not** a RADV bug, and the distinction matters (see
"What is not a RADV bug" below).

---

## 1. Where RADV sits in this stack

```
SkyLight / WindowServer
  └─ NVMTLDriver.bundle        Metal-over-Vulkan plugin  (nullarc, closed source, patched here)
       └─ libvulkan_radeon.dylib   RADV — Mesa's AMD Vulkan driver
            └─ Darwin winsys       src/amd/common/darwin/  (NOT upstream Mesa)
                 └─ PhxBringup.kext   PSP/MES/GPUVM bring-up, memory pools, user client
```

RADV is the layer that turns Vulkan calls into GPU commands and talks to the kext. A crash *inside*
RADV is a different class of failure from the plugin returning a nil texture, and the two were
initially conflated.

## 2. Getting the source

There is **no `Mesa3D/mesa` GitHub mirror** — that URL 404s. Use GitLab, at the exact base the
shipped driver was built from:

```bash
git init mesa && cd mesa
git remote add origin https://gitlab.freedesktop.org/mesa/mesa.git
git fetch --depth 1 origin f5cb8ee032adabef599ae892ec4e42d796b84da9
git checkout FETCH_HEAD
```

Then apply two patch series **in order**:

1. `Almosst-DEV/Cobalt64` → `mesa-patches/0001..0009`. This is what creates the entire Darwin winsys
   (`ac_darwin_drm.c`, `ac_darwin_kext.c`, `amdgpu_vamgr.c`, …). Those files do not exist upstream.
2. nullarc → `mesa-patches-phoenix/0001..0007` — the Phoenix/gfx1103 support.

All 16 apply cleanly with `git apply`. Without step 1 there is nothing to build for macOS.

### RADV needs `glslangValidator` (>= 12.2), and it cannot be disabled

`src/amd/vulkan/meson.build` does `subdir('bvh')` **unconditionally**, and `bvh/meson.build` invokes
`prog_glslang` to compile RADV's BVH/ray-tracing shaders. `with_bvh` is true whenever
`vulkan-drivers=amd`, so no `-D` flag turns it off. Configure fails with:

```
meson.build:755:15: ERROR: Program 'glslangValidator' not found or not executable
```

Build it from `KhronosGroup/glslang` tag `vulkan-sdk-1.4.363.0` (matches `api_version` in
`radeon_icd.json`), with `-DENABLE_OPT=OFF` to drop the SPIRV-Tools dependency and
`-DBUILD_SHARED_LIBS=OFF`. It installs `prefix/bin/glslang` plus a `glslangValidator` symlink; put
that prefix first on `PATH` before configuring Mesa.

Apple's bison 2.3 is **not** a problem here: `needs_flex_bison` is false for this configuration.

## 3. The bug: SIGSEGV at address 0x8 under memory pressure

### Symptom

WindowServer died with `EXC_BAD_ACCESS / KERN_INVALID_ADDRESS at 0x8` — not the `SIGABRT` of the
capture-texture failure. It happened while a residency pass was allocating a command buffer under
memory pressure.

### Diagnosis

The faulting frame was `radv_rra_accel_struct_buffers_unref`, called from
`radv_destroy_cmd_buffer`. In `radv_create_cmd_buffer` the original order was:

```c
radv_cmd_buffer_init_shader_part_cache(device, cmd_buffer);

result = radv_create_cmd_stream(...);          /* can fail */
if (result != VK_SUCCESS) {
   radv_destroy_cmd_buffer(&cmd_buffer->vk);   /* destroys a HALF-BUILT buffer */
   return vk_error(device, VK_ERROR_OUT_OF_DEVICE_MEMORY);
}

for (unsigned i = 0; i < MAX_BIND_POINTS; i++)  /* never reached on failure */
   vk_object_base_init(...);
cmd_buffer->accel_struct_buffers = _mesa_pointer_set_create(NULL);
cmd_buffer->ray_history = UTIL_DYNARRAY_INIT;
list_inithead(&cmd_buffer->msrtss_transients);
```

So when the cmd-stream allocation failed, `radv_destroy_cmd_buffer` walked fields that were still
zero. The exact address gives it away:

```c
struct set { void *mem_ctx; struct set_entry *table; ... };
```

`set_foreach_remove(NULL, …)` reads `NULL->table` — offset **8**. That is precisely the reported
`KERN_INVALID_ADDRESS at 0x8`.

Worth recording: the `msrtss_transients` list head was the first suspect and was **ruled out**,
because `struct radv_msrtss_transient`'s `link` is its first member and would fault at `0x0`, not
`0x8`. Matching the fault address to the struct layout is what identified the real site.

### Fix

Two changes, both in [radv-cmd-buffer-error-path.patch](radv-cmd-buffer-error-path.patch) (52 lines,
2 files):

1. **`radv_cmd_buffer.c`** — move every initialisation that `radv_destroy_cmd_buffer` touches
   *above* the fallible `radv_create_cmd_stream` call, so the error path always destroys a fully
   initialised object.
2. **`tools/radv_rra.c`** — make `radv_rra_accel_struct_buffers_unref` NULL-safe. This is needed
   independently: `_mesa_pointer_set_create()` can itself fail under memory pressure, so `buffers`
   can be NULL even with the reordering.

Apply with:

```bash
git apply /path/to/radv-cmd-buffer-error-path.patch
```

### Why this machine hits it

Upstream rarely sees `radv_create_cmd_stream` fail. Here the plugin's residency passes allocate
command buffers exactly when memory is exhausted, so the failure path is exercised routinely. The
bug is latent upstream and chronic on this driver stack.

## 4. Build and install

```bash
sh build-glslang.sh          # once; installs into radv-work/prefix
sh build-radv.sh             # meson configure + ninja -> src/amd/vulkan/libvulkan_radeon.dylib
```

`build-radv.sh` prepends the glslang prefix to `PATH`, fails loudly if `glslangValidator` is missing,
and removes a build directory left over from a failed configure (one without `build.ninja`).

Install with the guarded script, which checks architecture, `install_name`, and that the dependency
set is a superset of the shipped one, backs up, then ad-hoc codesigns:

```bash
sudo bash scripts/install-libvulkan-radeon.sh install <path>/libvulkan_radeon.dylib
```

### Build provenance caveat — read before trusting a rebuild

The rebuilt dylib differs from the shipped one by **more than this fix**: different compiler,
different Mesa build options, and the patch series reconstructed from public sources. It was
verified to be x86_64, to have a matching `install_name`, and to export the expected symbols
(including `_radv_rra_accel_struct_buffers_unref`), but it is **not** a bit-for-bit reproduction of
the vendor build. Treat "same source + one patch" as an approximation, not an identity.

## 5. What is *not* a RADV bug

The `SIGABRT` in `MetalBacking::AbortWithTextureInfo` is a **different failure** and was not fixed in
RADV. Its chain is:

- display power cycles make WindowServer create full-screen 4K capture surfaces;
- they accumulate (~570 MB per cycle) until both kext memory pools refuse;
- the plugin returns a nil `MTLTexture`;
- SkyLight aborts WindowServer on a nil capture texture.

RADV correctly reports `VK_ERROR_OUT_OF_DEVICE_MEMORY` there. Raising the kext's pool budgets only
postpones it. Details, measurements and the ruled-out hypotheses are in [SLEEP.md](SLEEP.md).

Two RADV *reporting* weaknesses did contribute to misdiagnosing that one, and are worth fixing
upstream but were not patched here:

- the system heap is advertised smaller than the kext's real cap;
- `heapUsage` is reported as 0 for both heaps while gigabytes are held, so
  `VK_EXT_memory_budget` cannot be used to see the pool filling.

The kext already supplies the truth (`inf.gtt_used`, and `m->gtt.heap_usage = k.gtt_used` in
`ac_darwin_drm.c`); the values are lost inside RADV's Vulkan budget path.

## 6. Adjacent plugin fixes (not RADV)

For completeness, since they were made in the same investigation — all in the closed-source Metal
plugin, `nvmtl_vk.c` / `NVMTLObjects.m`:

| Fix | What it does |
|---|---|
| system-pool awareness | tracks its own GTT bytes, which the VRAM budget could not see |
| VRAM rescue | when both pools refuse, takes VRAM below the soft headroom rather than returning nil |
| last-resort probe | the "system pool is full" latch may never be the reason a texture comes back nil; on the path where VRAM and the rescue both failed, the system pool is asked unconditionally |
| res4 | pages already-purged system-resident textures back onto the card — **largely inert here**, because SkyLight marks almost nothing purgeable (53 asks, 1 MB, in a whole WindowServer lifetime) |

A periodic re-probe was tried first and **failed**: the interval (64 skips) was larger than the entire
fatal episode (7 skips). The invariant that replaced it is the one worth keeping — an optimisation
that skips a call expected to fail must never be the reason an allocation returns nothing.