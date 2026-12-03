# WiFi / Bluetooth — card compatibility & swap guide (Chuwi AuBox 8745HS)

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
