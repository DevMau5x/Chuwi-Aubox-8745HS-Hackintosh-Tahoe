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

### 2026-12-02 — replacement card fitted, **not enumerating on the PCIe bus**

After replacing the stock card, no WiFi interface appeared. Measured, not assumed:

- `ifconfig -l` → only `en0` and `en1`, both RTL8125 Ethernet. No wireless interface.
- `system_profiler SPAirPortDataType` → software versions only, **no card listed**.
- No PCI device with a wireless class code (`0x028000`) anywhere in the tree.
- **`GPP6@2,2` — the bridge over the M.2 WiFi slot — has no child device at all.** The other GPP
  bridges enumerate their devices normally (RTL8125 ×2, NVMe).

**A card that does not enumerate cannot be fixed by a kext.** No driver binds to a device the bus
never reported. Work through this order before touching kexts:

1. **Seating** — M.2 2230 A/E-key cards need to be fully home and screwed down; a partially seated
   card often powers up but never links.
2. **Keying / bus type** — a CNVio2 card in an AMD slot will never enumerate (see the do-not-buy list
   above). This is the most common cause of a silent slot.
3. **BIOS** — check the M.2/WLAN slot is enabled and not set to a CNVio-only mode.
4. **Confirm the slot itself** — refit the stock RTL8852BE briefly: if it enumerates, the slot is fine
   and the new card is the problem.

### Identify the card by PCI ID, never by its marketing name

Marketing names are unreliable — a name like "AX706" does not map to a known Intel/Realtek/Broadcom/
MediaTek chipset, and several vendors reuse "AX###" branding across different silicon. Once the card
enumerates, get its actual ID:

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
| Intel AX211/AX201/AX411 | **no** | CNVio2, needs Intel PCH |
| Broadcom BCM943xx | only w/ OCLP | avoid on Tahoe |
| USB dongle | yes (driver) | fallback, no BT |