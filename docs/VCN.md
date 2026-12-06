# PhxBringup 47 on the AuBox

The included EFI replaces PhxBringup build 34 with build 47 from
[QiRanChenk's NullARC VCN branch at `96b2f8f`](https://github.com/QiRanChenk/nullarc/tree/96b2f8fffa3c80ad2e9bb926635c147d5c322174/video).
The AuBox patch preserves the 6144 MiB high VRAM budget, 6144 MiB GTT
budget, 512 page-table chunks, and allocation counters from the previous
AuBox build.

## What was verified

The reference Ryzen 7 8745HS and Radeon 780M booted directly from the
internal SSD on Tahoe 26.7.3 (`25G342`). The loaded PhxBringup UUID was
`C4617F81-36DE-3CC6-AE8A-1F55DD37BDAC`. Metal stayed active and the AOC
U27G4R switched to 3840 × 2160 at 144 Hz over DisplayPort. The startup
frame-counter test measured 143.4 Hz.

The owner reported significantly smoother desktop motion after the
upgrade. That is a subjective result. The owner also saw occasional
short streaks of colored pixels. The cause remains open.

VCN and MMHUB translation were disabled during this test, and the VCN
submission counter stayed at zero. H.264, HEVC and AV1 hardware decoding,
browser registration, and VCN behavior across sleep remain unverified on
the AuBox.

## Rebuild and verify

From the root of the pinned NullARC checkout, with `AUBOX_REPO` pointing to
this repository and `MACKERNELSDK` pointing to a local MacKernelSDK checkout,
apply the [AuBox kext patch](../patches/phxbringup-aubox-vcn.patch).

```bash
git apply "$AUBOX_REPO/patches/phxbringup-aubox-vcn.patch"
sh src/phxbringup/build.sh "$MACKERNELSDK"
shasum -a 256 src/phxbringup/build/PhxBringup.kext/Contents/MacOS/PhxBringup
```

The bundled executable's SHA-256 is
`0e893fc0af51ed9853f3ae99ab3078d729b3d77989f51bbf0fa99ef9a06f7ac4`.

The [upstream VCN notes](https://github.com/luuumi-dev/nullarc/issues/46)
describe the H.264, HEVC and AV1 path. For a future direct decode test,
apply [the verifier patch](../patches/nullarc-vcn-vtcheck.patch) to the same
NullARC checkout. It makes a decoder error, an incomplete frame sequence,
or a hash mismatch fail the check. Compare the full clip against software
decoding and confirm that the VCN submission counter increases.
