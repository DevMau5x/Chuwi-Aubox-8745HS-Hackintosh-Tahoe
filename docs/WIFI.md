# WiFi / Bluetooth — card compatibility & swap guide (Chuwi AuBox 8745HS)

## Current result (2026-12-04)

The test machine booted with FranciumOS AirPort_RTW89 **0.7.1** on the stock RTL8852BE.
Both `com.rtw89.driver` and `com.rtw89.front` were loaded. macOS reported an active
**WPA2-Personal** connection, an IPv4 address on `en2`, and the default IPv4 route through
`en2`. A WPA3-only join remains unverified. The older AirportRTW scan and handshake failures
below describe previous builds. See the [Wi-Fi summary](WIFI-SUMMARY.md) for the migration
and rollback details.

## Stock card: Realtek RTL8852BE (`10ec:b852`) — DOES NOT WORK on Tahoe

**Replace it. This is not a tuning problem.** On macOS Tahoe 26.7.x the stock card cannot be used as
working WiFi:

- Driven by `AirportRTW` (native Tahoe build). The kext loads and the chip powers up, so it *looks*
  present — but **scanning and association do not work reliably**: scan results never reach
  `airportd` and joins fail with a `-3905` timeout (upstream issues #16/#17).
- On this machine it frequently fails to join at all. Bluetooth is experimental at best.
- There is no kext setting, EFI quirk or firmware load order that fixes this; the limitation is in
  the driver's Tahoe support.

The kext is still shipped in the EFI so the card is *detected*, which is useful for confirming the
slot works — but plan on a swap (below) or Ethernet from the start.

## Recommended replacement: Intel AX210 (or AX200)
The AuBox WiFi slot is **M.2 2230 A/E-key**. Swap to:
- **Intel AX210** (Wi-Fi 6E + BT 5.3) — best choice, or **Intel AX200** (Wi-Fi 6 + BT 5.2).
- These are **PCIe** cards and work in an AMD M.2 slot.

### Do NOT buy (CNVio2 — will NOT work in an AMD slot)
- Intel **AX211 / AX201 / AX411 / AX101** (CNVio2 needs an Intel PCH).
- Killer **AX1650 / AX1675** (CNVio2 variants).
Only plain **AX210 / AX200** (PCIe) are safe.

### Kexts for AX210/AX200 on Tahoe
- WiFi: **AirportItlwm** (Tahoe build, e.g. laobamac/itlwm fork) — native WiFi menu.
- BT: **IntelBluetoothFirmware ≥2.5.3** (lshbluesky fork) + **IntelBTPatcher** + **BlueToolFixup**.
- Load order: Lilu → … → AirportItlwm; BT kexts after Lilu/VirtualSMC. `SecureBootModel=Disabled` (already set).

### EFI config changes for the swap
1. Remove `AirportRTW.kext` (file + `Kernel/Add` entry).
2. Add `AirportItlwm.kext`, `IntelBluetoothFirmware.kext`, `IntelBTPatcher.kext`, `BlueToolFixup.kext`.
3. Keep the existing NVRAM bluetooth empties (`bluetoothExternalDongleFailed=00`,
   `bluetoothInternalControllerInfo=0000…`) — already present.
4. Reboot; join via the WiFi menu.

## Swap attempt log

### 2026-12-02 — replacement fitted: **Intel AC 3168 (`3168NGW`)** — supported chip, but not enumerating

The replacement card's label reads **3168NGW**, i.e. the **Intel Dual Band Wireless-AC 3168**, M.2 2230.

Good news — it is a valid choice for this slot:

- **Discrete PCIe + USB**, *not* CNVio/CNVio2, so it is electrically compatible with an AMD M.2 slot.
  (The CNVio generation starts at 9560/AX201; 3168 predates it.)
- **Supported by itlwm**: its iwm HAL carries 3168-specific handling — `IWM_NVM_SDP` is documented in
  `itlwm/hal_iwm/if_iwmreg.h` as the "NVM format used by 3168 series".
- Expect **Wi-Fi 5, 1x1, ~433 Mbps** and BT 4.2. That is a step down from an AX210 (Wi-Fi 6E, 2x2),
  but it works and is far better than the stock Realtek.

Bad news — **the card is not reaching the PCIe bus**, so no kext can bind to it yet. Measured:

- `ifconfig -l` → only `en0` and `en1`, both RTL8125 Ethernet. No wireless interface.
- `system_profiler SPAirPortDataType` → software versions only, **no card listed**.
- No `pci8086,*` device anywhere in the tree, and no wireless class code (`0x028000`).
- **`GPP6@2,2` — the bridge over the M.2 WiFi slot — has no child device at all.** The other GPP
  bridges enumerate their devices normally (RTL8125 ×2, NVMe).

**A card that does not enumerate cannot be fixed by a kext.** No driver binds to a device the bus
never reported. Since the 3168 is the right *type* of card, work through the physical/firmware order:

1. **Seating** — M.2 2230 A/E-key cards must be fully home and screwed down. A partially seated card
   often powers up but never links. This is the first thing to rule out.
2. **BIOS** — check the M.2/WLAN slot is enabled.
3. **Confirm the slot itself** — refit the stock RTL8852BE briefly: if it enumerates, the slot is fine
   and the new card or its seating is the problem.
4. **Antenna/USB side** — BT on these cards rides the M.2 USB pins; a card can enumerate PCIe with BT
   still missing, so judge WiFi and BT separately.

### 2026-12-03 — reseated and cold-booted: still absent (software causes only *partly* checked)

After reseating the 3168 and a full power cycle (verified: fresh boot), the card is **still not on the
bus**. These were checked and ruled out — note this list missed **kernel patches**, which is where the
cause actually was (see the next section):

- **The slot is the right one.** `EFI/OC/config.plist` has a DeviceProperties entry for
  `PciRoot(0x0)/Pci(0x2,0x2)/Pci(0x0,0x0)` — that is `GPP6@2,2`, confirming GPP6 is the WLAN slot.
- **Nothing hides it.** That entry injects only `built-in = 01`, which is applied *after* enumeration
  and cannot prevent a device appearing. No ACPI patch disables the slot (the patch set is EC, PLUG,
  USB, ALIB/XLIB, XOSI, `XS3`→`_S3`, and MMIO fixes).
- **The bridge itself is fine.** `GPP6` is present with `IOPCIResourced = Yes`, exactly like GPP5/7/8
  which enumerate their devices normally. It simply has no child.
- **No WiFi kext is attached at all** (`kextstat` shows neither AirportRTW nor itlwm) — consistent with
  there being no device to match, not with a driver problem.

So the PCIe link is not training. Remaining causes are hardware/firmware:

1. **Decisive test — refit the stock RTL8852BE.** The README records it as *detected but unable to
   join*, i.e. it used to enumerate. If it appears again, the slot and BIOS are fine and the 3168 (or
   its seating) is at fault. If it does **not** appear either, the slot/BIOS is the problem.
2. **Seating again** — the M.2 screw must be fitted; a card resting at an angle contacts power but not
   the differential pairs.
3. **BIOS WLAN / radio-disable** — an asserted `W_DISABLE#` (rfkill) or a disabled WLAN slot can leave
   the card powered but silent on PCIe.
4. **Try the card in another machine** to rule out a dead card.

Do not add kexts while the slot is empty; it changes nothing and obscures the diagnosis.

### 2026-12-03 (later) — slot test: the slot enumerates the Realtek card immediately

The stock RTL8852BE was refitted into the same slot and cold-booted. It **enumerated immediately**:

```
GPP6@2,2 → IOPP → WLAN@0  ("pci10ec,b852")
                  └─ IOPCIEDeviceWrapper → AirportRTW (com.senmiko.AirportRTW 2.3.3)
```

A new `en2` interface appeared and `kextstat` shows AirportRTW attached. So **the M.2 slot, its PCIe
routing, the BIOS and the EFI are all working** — the earlier "empty GPP6" was the 3168 failing to
train a link, not a slot or configuration fault.

**First conclusion — "the card is dead" — was WRONG and is corrected below.** The 3168 was reported to
work in another hackintosh, so the card is known-good. What the slot test actually proves is narrower:
the slot works *with the Realtek card*, which does not mean it will enumerate every card.

### 2026-12-03 (hypothesis — later REFUTED, see below) — the AM5 PCI-enumeration patch was disabled

The difference is **timing, not hardware**. `EFI/OC/config.plist` carried this kernel patch **disabled**:

```
CaseySJ | IOPCIIsHotplugPort | Fix PCI bus enumeration on AM5 | 13.0+
  Identifier  com.apple.iokit.IOPCIFamily
  Base        __ZN17IOPCIConfigurator18IOPCIIsHotplugPortEP16IOPCIConfigEntry
  MinKernel   22.0.0     MaxKernel 25.99.99   (covers Tahoe 25.x)
  Find        84 00 75 4b   Mask ff 00 ff ff
  Replace     00 00 eb 00   ReplaceMask 00 00 ff 00
  Enabled     false      <-- the problem
```

The replace turns byte `0x75` (**JNE**, conditional) into `0xEB` (**JMP**, unconditional), so
`IOPCIIsHotplugPort` stops treating the port as hotplug. Without it, IOPCIFamily does not scan behind
some AMD GPP ports at boot, and **a card that trains its PCIe link slightly late is never enumerated**.

This *seemed* to explain every observation — Realtek trains in time and appears, Intel trains later and
is missed, the same card works elsewhere, and no seating or kext change helps. **It did not hold up:**
enabling the patch changed nothing (next section). It was a real gap in the config and worth fixing on
its own merits, but it is not why this card is invisible.

Its companion patches — `CaseySJ | probeBusGated | Disable 10 bit tags`, including the `26.0+` variant —
were **already enabled** here, so this was an incomplete set rather than a deliberate choice. (The other
disabled patches are alternative `_mtrr_update_action` PAT variants, where only one of each pair should
be on; those are correctly off.)

**Applied:** the repo's `config.plist` now has it on, and it is worth keeping (it applied cleanly with
no regression). To apply to a live ESP:

```bash
sudo bash scripts/enable-am5-pci-enumeration.sh
```

That backs up the config, verifies the patch is the right one and currently off, flips only that
`<false/>`, re-parses to validate, and prints the rollback. Then reboot **with the Intel card fitted**
and check:

```bash
ioreg -r -c IOPCIDevice -l | grep -oE '"IOName" = "pci8086,[0-9a-f]+"'
```

This patch changes PCI enumeration for *every* device, so it is boot-affecting: keep the backup, and
if the machine will not boot use OpenCore picker → Reset NVRAM or a backup EFI USB.

### 2026-12-03 (result) — the patch applied cleanly and the card is **still absent**: timing refuted

Enabling the patch did **not** make the 3168 appear. Crucially, this is a real negative result and not
a patch that silently failed — the OpenCore boot log proves it applied:

```
OCAK: 64-bit CaseySJ | IOPCIIsHotplugPort | Fix PCI bus enumeration on AM5 | 13.0+ replace count - 1
OC: Prelinked patcher result 19 for com.apple.iokit.IOPCIFamily (...) - Success
```

`probeBusGated 12.0-15.x` was correctly skipped on kernel 250600 and the `26.0+` variant succeeded, so
the whole CaseySJ set is active. No patch failures anywhere in the log. Read it with:

```bash
sudo bash scripts/oc-patch-log.sh
```

**Log filenames are UTC**, while macOS here is CET — `opencore-2026-12-03-190130.txt` is the 20:01:30
local boot. Do not mistake the newest log for a pre-change one.

After that boot the card was still absent from the **entire** PCI tree (not just GPP6), and no
`pci8086,*` device existed. The patch caused no regression: GPU, NVMe, both RTL8125 ethernets and the
4K display all enumerated normally. It is left enabled — it applied cleanly and is the standard AM5
fix — but it is **not** the reason this card is invisible.

**So the remaining difference is board-level, not software.** The most likely candidate is the PCIe
**reference clock / `CLKREQ#`** or **ASPM**: Intel WiFi cards gate their refclk on `CLKREQ#` and are
notably fussy about it, while Realtek tolerates a slot that does not wire it correctly. That fits every
observation — same slot, Realtek trains, Intel does not, Intel works in a different machine.

Next things worth trying, in order of cost:

1. **BIOS: disable ASPM** (and any "Native ASPM" / PCIe power-management option). This often disables
   CLKREQ gating too, and is reversible.
2. **BIOS: force the WLAN port to Gen1** if the option exists — slower link training is more tolerant.
3. **A different card** — but be honest about the risk: if this is a slot clock/CLKREQ issue, an
   **AX210 may fail to enumerate too**. It is not a guaranteed fix, and buying one on the assumption
   that the 3168 was faulty would be repeating the mistake above.
4. **Known-good fallbacks**: the two RTL8125 ethernets work, and a USB WiFi dongle with a macOS driver
   works (no BT).

### First-hand confirmation of the stock card's Tahoe failure

With the RTL8852BE refitted, the failure was reproduced directly rather than inherited from reports:

| Step | Result |
|---|---|
| card detected | `Card Type: Wi-Fi (0x10EC, 0xB852)`, `Firmware Version: AirportRTW2.3.3` |
| PHY / channels | 802.11 a/b/g/n/ac, full 2.4 + 5 GHz channel list advertised |
| `networksetup -setairportpower en2 on` | succeeds — `Wi-Fi Power (en2): On` |
| scan for networks | **zero networks returned** |
| association | `Status: Not Associated`, "You are not associated with an AirPort network" |

So the kext loads, the radio powers up, and the capability list looks healthy — but **no scan results
ever arrive**, which is exactly the upstream symptom. This is why "the card is detected" must not be
read as "the card works".

### Kexts once the 3168 enumerates

Same driver family as AX210/AX200 — itlwm covers both the AC (iwm) and AX (iwx) halves:

- WiFi: **AirportItlwm**. Note the upstream project ships plists only up to **Sonoma**
  (`AirportItlwm-Sonoma-Info.plist`); there is no official Tahoe build, so use the Tahoe fork
  (laobamac/itlwm) as for the AX cards.
- BT: **IntelBluetoothFirmware** + **IntelBTPatcher** + **BlueToolFixup**.
- Remove `AirportRTW.kext` (file + `Kernel/Add` entry) once the Realtek card is gone.

`AirportItlwm` matches on vendor only (`IOPCIPrimaryMatch = 0x00008086&0x0000ffff`) and then checks
the device ID internally, so a wrong-card kext will simply never attach — it will not tell you the
card is absent. Use the PCI enumeration check below to distinguish "absent" from "unsupported".

### Identify the card by PCI ID, never by its marketing name

Marketing names are unreliable. This card was first reported as "AX706", which maps to no known
Intel/Realtek/Broadcom/MediaTek chipset; the **label** read `3168NGW`, identifying it exactly as an
Intel AC 3168. Read the label, then confirm against the bus. Once the card enumerates, get its ID:

```bash
ioreg -r -c IOPCIDevice -l | grep -E '^\s*\+-o |"IOName" = ' | sed 's/^ *//'
```

Look for `pci8086,<id>` (Intel), `pci10ec,<id>` (Realtek), `pci14c3,<id>` (MediaTek) or
`pci14e4,<id>` (Broadcom) behind the WiFi slot's bridge. That vendor:device pair — not the label on
the card — determines which kext applies. For Intel PCIe cards it is `AirportItlwm`; MediaTek and Broadcom
need entirely different drivers (and Broadcom needs OCLP on Tahoe, which this build avoids).

## Other options
- **Broadcom** (BCM94360/94352/943602 etc.): native on older macOS but on Tahoe need **OCLP root patches**
  (breaks SIP/sealed volume) — avoid on this build.
- **USB WiFi dongle** with a macOS driver (chris1111 Wireless adapters) — works but occupies a port, no BT.
- **Ethernet** (RTL8125, `RTL812xLucy`) already works — reliable fallback.

## Summary
| Card | macOS Tahoe | Notes |
|---|---|---|
| RTL8852BE (stock) | **no** | AirportRTW loads but scan/assoc fails; replace it |
| **Intel AX210 / AX200** | **yes** | AirportItlwm + Intel BT kexts; recommended |
| Intel AC 3168 (`3168NGW`) | driver yes, **this board no** | itlwm-supported and works elsewhere, but never enumerated in this slot |
| Intel AX211/AX201/AX411 | **no** | CNVio2, needs Intel PCH |
| Broadcom BCM943xx | only w/ OCLP | avoid on Tahoe |
| USB dongle | yes (driver) | fallback, no BT |
---

## Why "a card close to the RTL8852BE but fully compatible" does not exist on Tahoe

Researched 2026-12-03 after the 3168 turned out to be a good card that this slot will not enumerate.
The intuition — stay electrically close to the Realtek that *does* enumerate — is right about
**enumeration**, but the compatibility blocker is not the card at all.

### The real blocker is Apple's scan filter, not the Realtek driver

From the `achcyano/AirportRTW89` README (an actively developed rtw89-based driver, distinct from the
`com.senmiko.AirportRTW 2.3.3` installed here):

> Under macOS Sonoma and Sequoia, `IO80211FamilyLegacy` contains Apple-proprietary scan filters that
> prevent non-Apple wireless hardware from passing scanned BSS nodes to CoreWLAN.

**That is precisely the symptom measured on this machine**: radio powers on, full PHY/channel list
advertised, scan returns zero networks, never associates. It is not a Realtek bug and not specific to
the 8852BE — it hits any non-Apple card driven through the private `IO80211Family`.

That driver lists these as supported, including the stock card:

| Chipset | PCI ID | Status in that project |
|---|---|---|
| RTL8922AE (Wi-Fi 7) | `10ec:8922` | Supported & verified, 200+ Mbps (measured on **Sequoia**) |
| RTL8852CE | `10ec:c852` | Supported |
| **RTL8852BE (stock)** | `10ec:b852` | **Supported** |
| RTL8852AE / 8852BTE / 8851BE | `10ec:8852` / `b85b` / `b851` | Supported |

So buying a "better Realtek" does not escape anything: on **Tahoe** that project requires
`IOSkywalkFamily.kext` + `IO80211FamilyLegacy.kext` restored via **OCLP**, plus a scan/node bypass
patch, `AMFIPass`, `amfi_get_out_of_my_way=0x1` (or `amfi=0x80`) with `ipc_control_port_options=0`,
`SecureBootModel=Disabled`, and an OCLP **Post-Install Root Patch**. That breaks SIP / the sealed
volume — the thing this build deliberately avoids.

### The way out is to change the driver *class*, not the card

Per the OpenIntelWireless FAQ:

> `itlwm.kext` uses Apple's public `IOEthernetController` instead of the private `IO80211Family`.

`itlwm` (**not** `AirportItlwm`) presents the card as an Ethernet NIC, so Apple's wireless scan filters
never apply and **no OCLP root patch is needed**. It is managed by **HeliPort**, not the native WiFi
menu. Documented trade-offs:

- no Location Services / Find My (the card reports as Ethernet);
- **no WPA2/3-Enterprise / 802.1X**;
- hidden networks only on iwm/iwn devices — an AC 3168 is iwm (OK), an AX210 is iwx (not OK);
- no Continuity (Handoff, Universal Clipboard) — those need `AirportItlwm`.

`itlwm` is **Intel-only**, so this path needs an Intel card that enumerates — which is the open
BIOS/`CLKREQ#` question above, not a driver question.

### Resulting options, cheapest first

1. **Intel card + `itlwm` + HeliPort** — no OCLP, SIP intact, no purchase if the 3168 can be made to
   enumerate (try BIOS ASPM / Gen1). Loses the native menu, Continuity and enterprise WiFi.
2. **Stock RTL8852BE + `AirportRTW89` + OCLP legacy stack** — **no purchase at all**, and gets the
   native menu, but requires root patching. Untested here, and risky for the hand-merged GPU stack.
3. **Ethernet** — both RTL8125 ports already work.

Correction to earlier wording in this file and the README: "no setting fixes it" was too strong for the
stock card. No *kext or EFI* setting fixes it, but an OCLP-based path does exist.

---

## 2026-12-03 — TESTED: stock RTL8852BE + legacy stack, EFI-only. Stack loads; scanning still fails.

The "Realtek + OCLP" path was implemented and booted. **Result: partial success, WiFi still not
usable.** Both halves are worth recording, because the positive half contradicts what this file said
earlier.

### What WORKED — the legacy stack loads with no root patch, no OCLP app, SIP intact

Earlier sections said this path "requires an OCLP Post-Install Root Patch" and "breaks SIP / the
sealed volume". **For loading the stack, that is not true.** Everything was done from the EFI:

- `IOSkywalkFamily.kext` and `IO80211FamilyLegacy.kext` fetched from
  `dortania/OpenCore-Legacy-Patcher/payloads/Kexts/Wifi/` (both zip hashes verified against the
  upstream git blob SHAs).
- The scan/node bypass applied to **our copy** of the family binary, then ad-hoc signed. Because the
  patched binary lives in the EFI, **no Apple system file is touched** — the sealed volume and SIP
  are untouched.
- Native `com.apple.iokit.IOSkywalkFamily` excluded via `Kernel → Block`; the three kexts injected via
  `Kernel → Add` after Lilu and AMFIPass.

Verified loaded after boot:

```
com.apple.iokit.IOSkywalkFamily       (1.0)          <- injected, native excluded
com.apple.driver.corecapture          (1.0.4)        <- pulled in on demand
com.apple.iokit.IO80211FamilyLegacy   (1200.12.2b1)
com.senmiko.AirportRTW                (2.0.0)        <- depends on the Legacy family
```

The loaded family's UUID `4C07538B-62EB-3D6D-AEF9-93BCDCF45FAB` **matches the patched staged binary
exactly**, so the bypass bytes really are in the running kernel image — this is not a case of the
patch silently missing.

Two traps found on the way, both worth knowing:

1. **The identifier is `com.apple.iokit.IO80211FamilyLegacy`**, not plain `IO80211Family`. The native
   `IO80211Family` (1200.13.1) is a *different* bundle, so it does **not** need blocking. Only
   Skywalk does.
2. **Building the driver from source produces a driver bound to the WRONG family.**
   `AirportRTW/Info.plist` in the source tree requires `com.apple.iokit.IO80211Family 1200.12.2b1`,
   which the *native, unpatched* family satisfies (1200.12.2b1 ≤ 1200.13.1, compatible back to 1.0).
   The **release** kext instead requires `com.apple.iokit.IO80211FamilyLegacy 600.0`, which is
   correct. Use the release artifact, or fix that dependency before building. A source build would
   appear to work and still return zero networks.

### What FAILED — scan results never reach CoreWLAN

The radio genuinely scans now, which is further than the stock `AirportRTW 2.3.3` ever got:

| Layer | Evidence | State |
|---|---|---|
| PCI enumeration | `pci10ec,b852`, `en2` present | works |
| Driver attached | `AirportRTW 2.0.0` → `IO80211FamilyLegacy` | works |
| Radio scanning | `RTW89ScanChannelCount` 354 → 1811, `RTW89BeaconProbeCount` 331 → 1205 | works |
| Driver BSS nodes | **`RTW89AppleScanResultNodeCount = 24`**, real channel/SSID/IE data | works |
| Apple fetching results | `RTW89AppleScanResultRequestCount` 1060 → 1435 | happens |
| **Kernel scan-result ioctl** | **`APPLE80211_IOC_SCAN_RESULT`, len[2272] → `return -1`** | **FAILS** |
| CoreWLAN / menu bar | 0 networks, `Status: Not Associated` | **empty** |

The decisive line, from `airportd`'s **own** auto-join attempts (pid 223), not from a test tool:

```
airportd[223] (IO80211) Apple80211IOCTLGetWrapper: ifname['en2'] IOCTL type 11/'APPLE80211_IOC_SCAN_RESULT', len[2272] return -1/0xffffffff
```

So the driver builds 24 nodes but the scan-result ioctl fails inside the kernel every time.

**Location Services was ruled out as the explanation.** It *does* affect an unentitled CLI tool — the
log says so explicitly:

```
locationServicesBlockBSSIDAccessForXPCConnection: Location Services disabled for non-entitled client (proc=.../swift-frontend)
Filtering BSSID and country code from scan results because location services not authorized for pid ...
```

but the ioctl fails for entitled `airportd` too, and **the menu bar is also empty** (checked by hand).
So this is a real failure, not a permission artifact of the test.

Also note `RTW89AppleScanRequestState` stays at `1` and `NodeCount` stays at `24` while the result
request counter climbs — consistent with a node iterator that never completes. Upstream has a commit
`fix(scan): reset node iterator and wrapping state on new scan request` in exactly this area. That is
a **hypothesis** about the mechanism, not a confirmed cause.

### No upstream fix available

`achcyano/AirportRTW89` HEAD is **one docs commit** past the `v1.0.0` release, and the tracker has a
single unrelated issue. The project is a burst of commits from 2026-10-17..21 and its only claimed
throughput verification is **RTL8922AE on Sequoia**. The **RTL8852BE + Tahoe** combination is listed
as supported but is unvalidated upstream, and now measured not working here.

### No collateral damage

Blocking Skywalk system-wide did not break anything else: ethernet `en1` active with the default
route, 4K@65 Hz intact, `debug.phx_hang_kills = 0`, no new WindowServer crash reports, and
**59 fps** against the ~57 fps baseline.

### The one variable still untested

The README's **OCLP Post-Install Root Patch** ("re-link wireless subsystems") was deliberately
skipped. It is the only documented step not performed. *Assessment, not a tested conclusion:* since
the failure is a kernel ioctl return and the same kext binaries are already loaded, root patching is
unlikely to change it — but OCLP installs them into the kernel collection rather than injecting them,
so it cannot be ruled out either. Trying it costs SIP and the sealed volume.

### Reproducing / reverting

```bash
sudo bash scripts/install-legacy-wifi.sh <staged-kext-dir>   # install
sudo bash scripts/install-legacy-wifi.sh --revert            # undo the config change
bash scripts/phx-wifi-check.sh                               # layer-by-layer check
swift scripts/phx-wifi-scan.swift                            # CoreWLAN scan (location-limited)
```

`scripts/patch-io80211-legacy.py` refuses a wrong-version binary: patterns 1 and 2 must match exactly
once, and pattern 3 (`0f8553010000`) matches **twice** in OCLP v1.0.0 — at `0xae873` and `0xccfec`. The
first is taken (as the author's script does) **and** asserted to lie within 4 KiB after pattern 2,
which holds: `0xae873` is 258 bytes past `0xae771`, inside the same scan routine, while `0xccfec` is
~125 KB away. The Apple kexts are deliberately **not** committed to this repo.

### Also tried and refuted: resetting the driver's scan state

Because `RTW89AppleScanRequestState` stays at `1`, a stuck node iterator was a plausible mechanism.
Power-cycling the radio (`networksetup -setairportpower en2 off` / `on`) did **not** help: the state
stayed `1`, `IOC_SCAN_RESULT` still returned `-1`, and CoreWLAN still saw 0 networks. The driver's node
count does change across scans (24 → 25 → 15), so the driver is rebuilding its list each time — the
loss is at the family hand-off, not in the radio or the node list.

### Ruled out: `AA-EION/RTL8852BE-macOS-WiFi` (checked 2026-12-03)

A repo named for exactly this card looks promising but is **an audited, deliberately disabled
prototype**, not a driver. Its own README and `docs/AUDIT.md` say so:

> The complete rtw89 MAC/firmware/DMA and station integration is not ready, so hardware loading
> remains disabled. This revision does not provide a working Wi-Fi connection and has no RTL8852BE
> hardware test result.

> Do not enable an OpenCore boot-time entry for this prototype.

The audit found the earlier baseline **fabricated firmware readiness** (no firmware bytes ever
reached the device), never read the physical eFuse, and used incompatible AX TX/RX packet layouts.
Those were contained, not completed: firmware H2C transport, MAC/DLE init, channel setup, IQK and
calibration are all still missing, and startup is blocked in compiled code — "boot flags do not
bypass the compiled startup block". There are **no releases**, and the repo was created and last
pushed on the same day (2026-10-10). Nothing was installed from it.

Two things worth noting rather than dismissing it:

- It presents an **Ethernet-style `en…` interface** with its own menu bar app, like `itlwm` — so even
  finished it would not use the native WiFi menu.
- By contrast, the `AirportRTW89` driver tested above **does** boot firmware and scan real air: we
  measured thousands of channel visits and 25 BSS nodes. So our remaining gap is the macOS family
  hand-off (`IOC_SCAN_RESULT`), **not** the radio or firmware — this audit is a useful measure of how
  much further along that driver is.

---

## 2026-12-03 (later) — SCAN FIXED. Root cause found and patched; a second, separate driver bug remains.

### The scan blocker was an ABI size mismatch, not the scan filter — FIXED

The family binary retains full symbols. Disassembling the ioctl handler that returned `-1`:

```
0000000000078a33 <getScanResult(IO80211Controller*, ..., apple80211req*, bool)>
  78a77: b8 16 00 00 00         movl $0x16, %eax
  78a7c: 81 7b 18 8c 04 00 00   cmpl $0x48c, 0x18(%rbx)   ; req_len must == 1164
  78a83: 0f 85 f9 01 00 00      jne  <error>
```

`1164` is `sizeof(apple80211_scan_result)` in this Ventura-era family: a 140-byte header plus
`asr_ie_data[1024]`. Confirmed against the driver's `include/Airport/apple80211_var.h`, and
`apple80211req` really does place `req_len` at `0x18` / `req_data` at `0x20`.
`APPLE80211_IOC_SCAN_RESULT` is indeed `11`.

**Tahoe's `airportd` sends `len[2272]`** — the struct grew. So every scan-result request was rejected
on size *before* the scan filter was consulted. The author's three patches all live in
`IO80211ScanManager` near `0xae873` and never ran. That is why the driver held 25 real BSS nodes while
the menu bar stayed empty, and why the same driver works on Sequoia.

**The fix is one byte:** `jne` (`0f 85`) → `jb` (`0f 82`), same compare and displacement. The branch now
fires only when `req_len < 1164`, so undersized buffers are still rejected and Tahoe's 2272 passes.
`copyIn`/`copyOut` keep their hardcoded `0x48c` length, so only the first 1164 bytes of the larger user
buffer are touched — no overflow either way. Implemented as a fourth patch in
`scripts/patch-io80211-legacy.py`, with a uniqueness check.

**Verified working:** 19 networks listed across 2.4 and 5 GHz, WPA2/WPA3, `error=0`. Previously zero.

Two measurement traps worth recording, both of which produced false FAILs here:

- A trailing `APPLE80211_IOC_SCAN_RESULT ... return -1` is **normal** — it is the iterator's
  end-of-list sentinel. Judging success by "any -1 present" is wrong.
- `system_profiler` shows SSIDs as `<redacted>` for an unentitled caller (Location Services). That is
  redaction, not absence: **count the entries, not the readable names.**

### The remaining bug: EAPOL M2 never reaches the wire (data-frame TX)

The driver logs unconditionally — `XYLog` is `kprintf("%s: " fmt, "itlwm", ...)`, so the prefix is
**`itlwm`**, not `AirportRTW`, and it goes to the kernel console buffer, readable only via
`sudo dmesg` (not `log show`). Captured:

```
itlwm: ieee80211_recv_4way_msg1      <- AP sends M1
itlwm: ieee80211_send_4way_msg2      <- driver builds M2
itlwm: ieee80211_send_eapol_key
itlwm: ieee80211_eapol_key_mic       <- MIC computed
   ... repeats 3-4x ...
itlwm: ieee80211_recv_deauth
itlwm: Deauth received, reason 15    <- 4-WAY HANDSHAKE TIMEOUT
```

**Reason 15 = the AP never received a valid M2.** The driver runs its *own* OpenBSD net80211
supplicant (not Apple's `RSNSupplicant`), builds M2 and computes the MIC, but the frame — EAPOL is a
*data* frame — never transmits. Corroborating counters:

| Counter | Value | Meaning |
|---|---|---|
| `AuthTxAckCount` / `AssocTxAckCount` | 199 / 206 | **management TX works** |
| `ActionTxAckCount` | 1555 | management TX works |
| `DataTxCount` / `TxDescDataCount` | 865 / 786 | data frames *counted* |
| `TxAvailableSlots` | **255, never consumed** | never entered a TX ring |
| `TxReportCount` / `TxReportAttempts` | **0 / 0** | no TX completions |
| `OutputQueueActive` / `OutputQueueLength` | 0 / 0 | output queue idle |
| `ProtectedTxCount`, `LastTxCipher` | 0, 0 | no keys — handshake never finished |
| `AssociationRecoveryTriggerCount` | 192 and climbing | re-associating in a loop |

So: management frames transmit, data frames silently do not. No TX error is logged anywhere.

### Hypotheses tested and REFUTED (both were mine)

1. **Private Wi-Fi Address / MAC randomization.** airportd logged it would associate as
   `1a:83:fe:c7:d6:f4` while the driver and interface stayed on `48:bc:0e:50:e5:c4`, which looked like
   a PTK derivation mismatch. Turning the private address off changed nothing — keys still never
   installed. **Refuted.**
2. **The router's WPA2/WPA3 mixed mode.** The saved network was `security=wpa3-transition`. A
   **Poco F7 hotspot** on a different AP and channel reproduced the identical reason-15 timeout.
   **Refuted — the AP is not involved.**

Also checked and ruled out: the driver's TX descriptor definitions in `rtw/hal_rtw89/driver/txrx.h`
**do** match Linux's AX layout (`TXWD_BODY0_WP_OFFSET`, `BODY1_ADDR_INFO_NUM`,
`BODY2_MACID/QSEL/TXPKT_SIZE`), so this is not the naive-port descriptor error documented in the
`AA-EION` audit. And `setCIPHER_KEY` in `AirportRTW/AirportSTAIOCTL.cpp` is **correct** — PTK (flags 4)
and GTK (flags 0) both call `setPTK`/`setGTK` and post `APPLE80211_M_RSN_HANDSHAKE_DONE`. It is simply
never called, because the handshake dies first.

### What a fix would require

The defect is inside the driver's data-TX submission path, so it needs a source change and a rebuild.
Two practical obstacles:

- **Xcode is not installed on this machine** (only Command Line Tools), and the project builds via
  `xcodebuild` — there is no Makefile. A rebuild means installing Xcode first.
- The release kext compiles **only** `AirportRTWInterface` (the legacy IO80211 interface). There is no
  Ethernet/Skywalk variant in the binary, so there is no plist-only way to switch to a different TX
  path.

A plausible mechanism, **not yet confirmed**: `RTW89TxDescMacId = 0`. On rtw89, data TX needs a station
MACID registered with the firmware via H2C; management frames do not. If the station is never added,
data TX would fail while management works — which is exactly the observed split.

### Current honest status

**Scanning works. Networking does not.** The card discovers and lists networks, associates, and then
gets deauthenticated with reason 15 every time. No IP, no traffic. Ethernet remains the working path.

---

## Update: the TX-path diagnosis above is refuted by the driver's own counters

The section above concluded the defect was in data-TX submission, with `RTW89TxDescMacId = 0` as a
plausible mechanism. **Both are wrong**, and the release kext's own diagnostics prove it:

```
[RTW89-DIAG][EAPOL][TXRPT] raw=0x00 done=1 retry_limit=0 lifetime=0 macid_drop=0 ring_tx=4814 ring_ack=4803
```

`done=1`, `macid_drop=0`, and the ring counters advance: **M2 is transmitted and 802.11-ACKed by the
AP.** MACID 0 is accepted. Furthermore `ieee80211_recv_4way_msg1` runs on every attempt, which means
unicast **data** frames are also received, LLC-decapsulated and EAPOL-parsed correctly. So the data
path is proven working in *both* directions; an open-network test would add nothing.

An AP that ACKs M2 and then re-sends M1 with a *new* replay counter (observed: 1,2,3,4, then restart
at 1) is not failing to hear us — it is **rejecting M2's contents** and restarting the handshake.

### Also refuted, by reading the source and the frame bytes

- **`AKM_PSK | AKM_SHA256_PSK` OR'd together** ([AirportRTW.cpp:171](AirportRTW/AirportRTW.cpp)) is a
  *capability mask*, not a selection. `ieee80211_choose_rsnparams()`
  (`ieee80211_node.c:1592-1605`) narrows it to exactly one AKM, preferring SHA256-PSK. Not a bug.
- **SHA256 AKM / PMF selected wrongly.** The captured M2 carries key info `0x010a` → descriptor
  version **2 = HMAC-SHA1-128**, i.e. plain WPA2-PSK was negotiated, and the AP agrees (its M1 passes
  the descriptor gate at `ieee80211_pae_input.c:146`, which would drop a mismatched version).
- **PSK clobbered by ioctl ordering.** `ieee80211_ioctl_setwpaparms()` does not touch `ic_psk` or
  `IEEE80211_F_PSK`; only `ieee80211_disable_rsn()` does. The `memcpy` at `AirportRTW.cpp:174` survives.
- **MIC/KDF/M2 construction.** `ieee80211_prf`, `ieee80211_kdf`, `ieee80211_derive_ptk`,
  `ieee80211_eapol_key_mic` and `ieee80211_send_4way_msg2` are faithful OpenBSD, and the same code
  works in itlwm on hackintoshes. M2 is `memset` to zero before use, so the MIC field starts clean.

### The real obstacle: the evidence is truncated, not the theory

Two fields decide this, and neither is visible in the log:

| offset in M2 | field | why it matters |
|---|---|---|
| 113..128 | Key MIC | what the AP validates |
| 131..152 | RSN IE | must byte-match the Association Request's RSN IE |

The driver dumps only the **first 64 bytes** of each tagged frame —
`for (i = 0; i < min_t(u32, skb->len, 64); i += 16)` in `rtw/hal_rtw89/driver/core.c`. M2 is 153 bytes
and the Association Request is 124, so both cut off before the interesting part.

**No Xcode is needed to lift that cap.** `min_t(u32, skb->len, 64)` compiles to two identical 13-byte
sequences (loop preheader `0x43b77` and latch `0x43ba4`); replacing each with `mov eax, 0x200` plus
NOPs raises the cap to 512 without changing any instruction length. It is safe to drop the `min`
entirely because the chunk function already clamps every read (`if (off >= len) return;`). The
`cmovb` must be removed with the `cmp`, or `eax` would depend on a stale carry flag.

Scripts: `scripts/find-rtw89-dump-cap.py` (locates the sites), `scripts/patch-rtw89-dump-cap.py`
(patches a copy, gated on both sites and their spacing), `scripts/install-rtw89-dump-cap.sh`
(ESP install, backs up first, `--revert`), `scripts/decode-rtw89-eapol.py` (reassembles the rows and
compares the two RSN IEs).

### Current honest status

Unchanged: **scanning works, joining does not.** What has changed is that the failure is now confined
to M2's MIC or its RSN IE, and the next capture will show which.

---

## 2026-12-04 — the POCO F7 test: the AP is genuinely WPA2, but macOS's saved profile is not

The summary's leading hypothesis was WPA2/WPA3 **transition mode**: macOS picks SAE, the driver
fakes WPA2, the two PMKs differ, the MIC can never match. The free test for it was "set the AP to
WPA2-PSK only and join". That test has now effectively been run — the **POCO F7 hotspot is WPA2-only
and joining still fails** — and airportd's own log says why the hypothesis does not hold here.

### Measured, from airportd (not from the phone's UI)

```
AUTO-JOIN: Already associated and network transition is not allowed
  (ssid=<redacted> (453735963), security=wpa2-personal,
   rsn=[mcast=aes_ccm, bip=none, ucast={ aes_ccm }, auths={ psk }, mfp=no, caps=0xC],
   channel=2g1/20, rssi=-45,
   match=[ ... security=wpa3-transition, privateMAC=[...],
           addedAt=[2026-12-03 21:35:35.619 +0100 (reason=WiFi Menu)] ])
```

The SSID is `POCO F7_2652` (`networksetup -listpreferredwirelessnetworks en2`). Two different
security values in one line, and they are not the same thing:

| field | value | what it is |
|---|---|---|
| `security=` on the BSS | **wpa2-personal**, `auths={psk}`, `mfp=no` | the AP's **RSN IE off the air**, parsed by Apple |
| `security=` inside `match=[…]` | **wpa3-transition** | the **saved profile**, stored 2026-12-03 21:35 |

So the phone really is broadcasting plain WPA2-PSK / CCMP / no PMF — **the transition-mode
hypothesis is refuted for this AP by direct measurement**, not by inference. What is left is that
macOS still holds the profile it created when the hotspot *was* in transition mode.

**Hypothesis (tested 2026-12-04, REFUTED — see below):** airportd drives the join from that stale
profile, so the auth type and key material it hands the driver are not the ones a plain-WPA2 join
needs.

**Test run:** the profile was deleted, the radio power-cycled, and the network rejoined so macOS
built a fresh profile from the current RSN IE.

```bash
networksetup -removepreferredwirelessnetwork en2 "POCO F7_2652"
networksetup -setairportpower en2 off && sleep 3 && networksetup -setairportpower en2 on
# then rejoin with the password
```

**Result: still fails, identically.** The new join logs the AP with **no stale `match=[…]` clause**:

```
AUTO-JOIN: Updated associated network (ssid=… (453735963), security=wpa2-personal,
  rsn=[mcast=aes_ccm, bip=none, ucast={aes_ccm}, auths={psk}, mfp=no, caps=0xC],
  channel=2g11/20, rssi=-57)
…
Failed to associate … error code -3905, retrying
Join timed out and not the last attempt, stop EAPOL and disassoc
```

`RTW89LastAssocResponseStatus = 0` (association accepted), `ProtectedTxCount = 0`,
`LastTxCipher = 0`, `DHCPTxCount = 0`, `ifconfig en2` inactive with no `inet`.
So **the stale profile was real but is not the cause.** Both AP-side and profile-side security
explanations are now eliminated by measurement: a genuinely WPA2-PSK AP, joined from a genuinely
WPA2-PSK profile, still cannot complete the handshake.

One variable is still live and was *not* eliminated by this test: airportd continues to log
`WFMacRandomisation : Private mac address being used : b6:fc:6d:70:14:b9` — a fresh random MAC per
attempt — while the interface stays on `48:bc:0e:50:e5:c4`. Turning Private Wi-Fi Address off for
the new profile is still worth doing, but the earlier "refuted" verdict on it rested partly on
driver log lines that print two MACs through the shared `ether_sprintf` buffer (see below), so it
deserves one clean retest rather than being assumed away.

### A second, separate problem: airportd stops retrying while the driver claims "associated"

After the join times out, the log shows:

```
Failed to associate to Wi-Fi network <redacted>, returned error code -3905, retrying
Join timed out and not the last attempt, stop EAPOL and disassoc
...
AUTO-JOIN: Already associated and network transition is not allowed
AUTO-JOIN: Scheduling auto-join retry attempt in 480328ms
```

`RTW89Net80211State = 4` (`IEEE80211_S_RUN`): the driver entered RUN on the Association Response,
**before** the 4-way handshake finished, and never left. Apple therefore believes the interface is
associated, refuses to re-run auto-join, and backs off for ~8 minutes — while there is no IP. This
is why the machine sits "half connected" instead of visibly retrying. Any retest should power-cycle
the radio first (`networksetup -setairportpower en2 off` / `on`) so the state is not carried over.

### Which supplicant is actually running — settled, and it is deliberate

The driver has two mutually exclusive builds:

- `USE_APPLE_SUPPLICANT`: EAPOL is passed straight up to Apple's supplicant
  (`ieee80211_input.c`), and the Association Request uses `ic->ic_rsn_ie_override` — the RSN IE
  Apple built (`ieee80211_output.c`).
- otherwise: the driver runs its **own OpenBSD net80211 supplicant**.

The loaded release kext is the **second** kind. Two independent proofs: the binary contains
`"Duplicate EAPOL packet to user space"`, a string that exists only in the `#else` branch, and the
kernel log shows `ieee80211_recv_4way_msg1` / `send_4way_msg2` / `eapol_key_mic` running.

This is **not** a misconfiguration. Mapping every build config in `AirportRTW.xcodeproj`:

| target | `USE_APPLE_SUPPLICANT` |
|---|---|
| High Sierra … Monterey (`__MAC_10_13` … `__MAC_12_0`) | **defined** |
| Ventura (`__MAC_13_0`), Sonoma 14.0, Sonoma 14.4 | **not defined** |

The author switched to the driver's own supplicant from Ventura onwards, and that is the path
verified upstream on Sequoia. So "just build with `USE_APPLE_SUPPLICANT`" would revert a deliberate
decision, not fix an oversight. It remains a cheap experiment, but it is not the obvious answer.

### A logging trap that invalidates MAC comparisons: `ether_sprintf`

`ieee80211_var.h` defines:

```c
static char* ether_sprintf(const uint8_t *ap)
{
    static char etherbuf[18];               /* ONE shared buffer */
    snprintf(etherbuf, sizeof(etherbuf), "%6D", ap, ":");
    return (etherbuf);
}
```

Any single `XYLog`/`printf` with **two** `ether_sprintf()` arguments prints the same address twice —
whichever the compiler evaluated last. Several driver lines do exactly that, including the
`PTKDIAG … ap=%s self=%s` line added earlier. **A "the two MACs match" conclusion drawn from such a
line is worthless.** Compare MACs from frame bytes, or format them into separate buffers first.

### Corrections to earlier notes in this repo

- **"Xcode is not installed"** is out of date. `/Applications/Xcode-16.4.0.app` is present and its
  `xcodebuild` is a universal binary with an **x86_64** slice, so it is usable on this AMD machine.
  The only thing missing is the licence: `xcodebuild` exits with *"You have not agreed to the Xcode
  license agreements"*. `sudo xcodebuild -license accept` (with
  `DEVELOPER_DIR=/Applications/Xcode-16.4.0.app/Contents/Developer`) clears it.
- **`phx-wifi-check.sh` reported a false "0 networks / FAIL".** Tahoe renamed the profiler section
  from `Other Local Wi-Fi Networks` to `Local Wi-Fi Networks`; the script matched the longer name
  only. Fixed to match both. Scanning is fine — **27 networks** on the re-run.

### Tooling added for the next capture

| Script | Purpose |
|---|---|
| `scripts/phx-wifi-capture.sh` | Read-only bundle: `sudo dmesg` + ioreg counters + airportd's join/security lines + ioctl lengths, taken together before the kernel buffer wraps |
| `scripts/verify-rtw89-handshake.py` | Recomputes PSK → PTK → MIC offline from the capture and reports **which stage** diverges. Passphrase read with echo off, never stored |
| `patches/rtw89-ptk-diag-and-legacy-dep.patch` | Source diagnostics: `PTKDIAG`/`PTKDIAG2` (AKM, PMK/KCK fingerprints, both MACs, both nonces) and `EAPOLTX`/`EAPOLTXHEX` (**the whole M2**, so the MIC at 81..96 and the RSN IE are visible) |

The release kext dumps only the first 64 bytes of an encapsulated frame, which stops before both
fields that decide this. The patch adds the dump **in source**, honouring the "no more binary
patching of this driver" rule. All four touched files pass `clang -fsyntax-only` in **both**
supplicant modes.

`verify-rtw89-handshake.py` was self-tested against a synthetic, known-good M2 (all four stages
report MATCH) and against a wrong passphrase (stages 1–3 report MISMATCH).

### Status

Unchanged: **scanning works, joining does not.** What changed is that the AP-side explanation is
now measured and eliminated for this network, a stale-profile mismatch is measured and untested,
and the capture that would settle the key derivation is prepared.
