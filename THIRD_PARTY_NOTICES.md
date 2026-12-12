# Third-party components

This snapshot bundles third-party binaries for reproducibility. All rights remain with their authors.

| Component | Author / source | License |
|---|---|---|
| OpenCore, Lilu, VirtualSMC, AppleALC, RestrictEvents, WhateverGreen deps | Acidanthera | BSD-3-Clause |
| nullarc PhxBringup, including the VCN 4.0.2 port | luuumi-dev/nullarc, QiRanChenk/nullarc, Vermilion contributors | [MIT](LICENSES/nullarc-MIT.txt) |
| NullARC PhxAccel and NVMTL | luuumi-dev/nullarc | PolyForm-Noncommercial-1.0.0 (see nullarc LICENSES) |
| Mesa RADV for NullARC | Mesa and nullarc contributors | MIT |
| hibernate-resume branch, WujieSleepPolicy, phxwake origin | QiRanChenk/nullarc / MECHREVO-WUJIE15XA | per repo |
| HDMI main-head EDID / backlight / VRAM-pool fixes | pcdgck/gem12-tahoe-hackintosh | MIT (docs/config) |
| vbl-timing / dbuf patch | izerok/k8-tahoe-hackintosh | per repo |
| AirportRTW (RTL8852BE) | souissiak1-maker/AirportRTW | per repo (itlwm-derived, GPL-2.0 portions) |
| AirPort_RTW89 0.7.1 (optional download) | FranciumOS-org/AirPort_RTW89 | GPL-2.0, with upstream component and firmware notices |
| RealtekBluetoothFirmware 1.0.0 | [Nguyen12345tt, tagged source](https://github.com/Nguyen12345tt/RealtekBluetoothFirmware/tree/1.0.0) | GPL-3.0-only and the bundled Realtek firmware license |
| BlueToolFixup 2.7.2 | [Acidanthera BrcmPatchRAM, tagged source](https://github.com/acidanthera/BrcmPatchRAM/tree/2.7.2) | GPL-2.0 |
| SimpleHDA | laobamac/SimpleHDA | per repo |
| AMDRyzenCPUPowerManagement 0.7.2 | [trulyspinach/SMCAMDProcessor](https://github.com/trulyspinach/SMCAMDProcessor/tree/029ef3a), with [QiRanChenk's modifications](https://github.com/QiRanChenk/MECHREVO-WUJIE15XA-8745HS-Hackintosh/tree/1ad2513d9c6e876b68393867e61caa4246232c00/patches) | [BSD-3-Clause](LICENSES/SMCAMDProcessor-BSD-3-Clause.txt) with upstream patch attribution |
| USBToolBox / UTBDefault | USBToolBox | per repo |
| PhxXhciKick | kevin8717/TongFang-7840HS-Hackintosh | per repo |
| WujieXhciIntx | QiRanChenk/MECHREVO | MIT |
| RTL812xLucy | Realtek RTL8125 driver author | per repo |
| AMFIPass | dhinakg/AMFIPass | per repo |
| GPU firmware (gc_11_0_1, psp_13_0_4, sdma_6_0_1, dcn_3_1_4_dmcub) | linux-firmware (AMD) | AMD linux-firmware license |

The merged PhxAccel and PhxBringup in this repo combine the above patches.
See [the hardware notes](docs/NOTES.md) for provenance. The
[AuBox framebuffer patch](patches/phxaccel-aubox-display.patch) applies to the
reference PhxAccel source at commit `1870c02` and is distributed under the
same PhxAccel license. The [NVMTL IOSurface cache patch](patches/nvmtl-iosurface-cache.patch)
is distributed under the NVMTL license.
The [VCN notes](docs/VCN.md) pin the PhxBringup source and record the
AuBox patches. The VCN verification script changes are MIT, with upstream
copyright held by QiRanChenk.
No Apple copyrighted material is included.
