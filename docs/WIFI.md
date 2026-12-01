# WiFi / Bluetooth — card compatibility & swap guide (Chuwi AuBox 8745HS)

## Stock card: Realtek RTL8852BE (`10ec:b852`) — NOT recommended
- Driven by `AirportRTW` (native Tahoe build). It loads and powers up, but **scanning/association are
  unreliable on Tahoe 26.7.x** (upstream issues #16/#17: scan results never reach airportd, -3905 timeout).
  On this machine it frequently fails to join. Bluetooth is experimental at best.
- Fine to *try* (kext included in the EFI), but do not rely on it.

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

## Other options
- **Broadcom** (BCM94360/94352/943602 etc.): native on older macOS but on Tahoe need **OCLP root patches**
  (breaks SIP/sealed volume) — avoid on this build.
- **USB WiFi dongle** with a macOS driver (chris1111 Wireless adapters) — works but occupies a port, no BT.
- **Ethernet** (RTL8125, `RTL812xLucy`) already works — reliable fallback.

## Summary
| Card | macOS Tahoe | Notes |
|---|---|---|
| RTL8852BE (stock) | unreliable | AirportRTW experimental; scan/assoc fails |
| **Intel AX210 / AX200** | **yes** | AirportItlwm + Intel BT kexts; recommended |
| Intel AX211/AX201/AX411 | **no** | CNVio2, needs Intel PCH |
| Broadcom BCM943xx | only w/ OCLP | avoid on Tahoe |
| USB dongle | yes (driver) | fallback, no BT |