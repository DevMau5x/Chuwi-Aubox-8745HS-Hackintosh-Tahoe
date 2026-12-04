# WiFi on the Chuwi AuBox 8745HS — summary of everything tried

Machine: Chuwi AuBox 8745HS (AMD Ryzen 7 8745HS), macOS Tahoe 26.7.3, OpenCore.
Stock card: **Realtek RTL8852BE (`10ec:b852`)**. Full detail and raw evidence: [WIFI.md](WIFI.md).

## WPA2 and WPA3 driver update

The running `com.senmiko.AirportRTW` build (`D525E618…`) scans and associates, but the
WPA2-Personal join stalls in the four-way handshake. The precise cause of that timeout
remains unconfirmed. This build's WPA3 path falls back to WPA2, so a fix to its WPA2
handshake alone would still leave WPA3-only networks unsupported.

[FranciumOS AirPort_RTW89 0.7.1](https://github.com/FranciumOS-org/Airport_RTW89/releases/tag/v0.7.1-BETA)
is a different driver. Upstream reports WPA2 and WPA3 support on the RTL8852BE and Tahoe.
This release also fixes handling of a Tahoe join request that carries the Wi-Fi password
inside the request. The migration keeps the existing IOSkywalkFamily and
IO80211FamilyLegacy bundles, disables both older Realtek drivers, and enables the new driver
and its Wi-Fi front end. It keeps WPA3 enabled and turns off the optional AWDL channel
sharing for the initial Wi-Fi validation.

AirPort_RTW89 0.7.1 is installed on the internal EFI (`disk0s1`). The updated plist
passed lint, both new entries are enabled in dependency order, and the previous config
is backed up on the ESP. After reboot, both 0.7.1 kexts loaded and the stock RTL8852BE
connected to a WPA2-Personal network with an IPv4 address and default route on `en2`.
A WPA3-only join remains unverified.

After restarting, check that `kmutil showloaded | grep com.rtw89` shows both
`com.rtw89.driver` and `com.rtw89.front` at 0.7.1. Join a WPA2-Personal-only AP, then a
WPA3-Personal-only AP, through the Wi-Fi menu. Confirm an IP and traffic via the Wi-Fi
interface on each. A transition-mode join alone cannot establish WPA3 support.

To roll back, restore `config.plist.pre-francium-wifi` to `config.plist` on the same ESP
and restart. Use a known-good EFI USB to boot if needed. The previous kexts stay in place.

## Bluetooth isolation

macOS reported Bluetooth off, but the internal Realtek Bluetooth USB device
(`0bda:b85b`) still enumerated on XHC0 port 5. The internal EFI's USBToolBox
injector now has an XHC0-specific map that omits port 5 and retains ports 1–4
and 6–7. The keyboard hub and USB receiver were on port 3. This masks the USB
Bluetooth function in macOS. PCIe Wi-Fi remains configured as before.

After reboot, `ioreg -p IOUSB -w0` should no longer show `Bluetooth Radio`.
Retest Wi-Fi after the idle interval that previously triggered the failure.
To undo, restore `EFI/OC/UTBDefault.Info.plist.pre-bluetooth-disable` on the ESP
to `EFI/OC/Kexts/UTBDefault.kext/Contents/Info.plist` and restart.

The sections below record work on the previous driver.

---

## Where it stands

| Capability | Status |
|---|---|
| Card enumerates on the PCIe bus | ✅ works |
| Driver attaches (`AirportRTW`) | ✅ works |
| Legacy wireless stack loads (EFI-only, no root patch) | ✅ works |
| **Scanning — networks appear** | ✅ **FIXED** (8–19 networks, 2.4 + 5 GHz) |
| Association | ✅ works |
| **4-way handshake / joining** | ❌ **fails — deauth reason 15** |
| IP address / traffic | ❌ none |
| Ethernet (`en1`) | ✅ unaffected throughout |

**One sentence:** scanning is solved and verified; joining is not, and the failure is now
narrowed to the WPA key handshake.

---

## Track 1 — hardware (abandoned)

| Attempt | Result |
|---|---|
| Fit an **Intel AC 3168** (`3168NGW`) — a supported chip | Never enumerated. Not visible on the PCI bus at all. |
| Reseat + cold boot | Still absent. |
| Enable the **AM5 PCI-enumeration kernel patch** (timing hypothesis) | Applied cleanly, card **still absent** → hypothesis refuted. |
| Put the Realtek back in the same slot | Enumerates immediately → **the slot is good; the 3168 itself is at fault.** |

Conclusion: likely board-level PCIe refclk / `CLKREQ#` behaviour with that card. The user chose
to make the **stock Realtek** work instead of buying more hardware.

Also ruled out: **`AA-EION/RTL8852BE-macOS-WiFi`** — audited; hardware loading is compiled out,
no releases, no hardware test result. A prototype, not a driver.

---

## Track 2 — the software stack (worked)

The stock driver (`senmiko 2.3.3`) binds to Apple's native Tahoe wireless stack and returns
**zero networks**. The way out is to change the *driver class*, not the card: inject the
**legacy** wireless stack and use a driver written against it.

Injected via OpenCore, entirely from the EFI:

- `Kernel → Add`: `IOSkywalkFamily` → `IO80211FamilyLegacy` → `AirportRTW89`, in that order,
  directly after `AMFIPass`.
- `Kernel → Block`: native `com.apple.iokit.IOSkywalkFamily` (`Strategy: Exclude`).
- Old `AirportRTW.kext` entry set `Enabled=false`, not deleted — rollback is a flag flip.

**Verified result: no OCLP application, no Post-Install Root Patch, no sealed-volume or SIP
change.** The patched Apple binary lives in the EFI, not in `/System`. This corrected the
README's earlier advice that a root patch was required.

---

## Track 3 — the scan blocker (found and fixed)

The prevailing theory was Apple's **scan filter** blocking non-Apple hardware. That was wrong.

**Actual root cause: an ABI size mismatch.** The legacy family's `getScanResult` demands
`req_len == 1164` (`0x48c`, the Ventura-era `apple80211_scan_result`). Tahoe's `airportd` sends
**2272**. Every request was rejected on size *before* the filter ever ran.

Fix: one byte — `jne` → `jb` (`0f 85` → `0f 82`) at `0x78a7c`, so the check accepts a larger
structure. Applied alongside the author's three scan-bypass patches, all gated on exact,
unique pattern matches.

**Result: 0 → 19 networks** across 2.4 and 5 GHz. Confirmed by UUID that the patched binary is
the one actually loaded. No collateral damage: ethernet up, 4K intact, `phx_hang_kills=0`,
59 fps vs a 57 fps baseline.

---

## Track 4 — the join failure (open)

### The evidence chain

1. Association succeeds.
2. `ieee80211_recv_4way_msg1` runs — so **M1 is received and parsed**.
3. M2 is built and transmitted. The driver's own counters:
   `[TXRPT] done=1 macid_drop=0 ring_tx=4814 ring_ack=4803` — **M2 is sent and 802.11-ACKed**.
4. The AP re-sends M1 with a **new replay counter** (1,2,3,4, then restart) — a full handshake
   restart, not a retransmission.
5. Deauth **reason 15 = 4-way handshake timeout**.

Because unicast data frames are provably received *and* transmitted, **the data path works in
both directions**. An open-network test would add nothing. The AP is rejecting M2's *contents*.

### Hypotheses tested and refuted

All of these were mine, and each is recorded with the evidence that killed it:

| Hypothesis | Refuted by |
|---|---|
| Private/randomised MAC breaking the MIC | MACs in the frame dump match |
| MACID 0 invalid for data TX | `macid_drop=0`, `done=1` |
| Off-channel `roc_queue` parking | TX report shows the frame completing |
| "Data frames never enter a TX ring" | Ring counters advance |
| `AKM_PSK \| AKM_SHA256_PSK` OR'd together is a bug | It's a capability mask; `ieee80211_choose_rsnparams` narrows it to one AKM |
| SHA256 AKM / PMF wrongly selected | M2 key info `0x010a` → descriptor **v2 = HMAC-SHA1-128**, plain WPA2-PSK |
| PSK clobbered by ioctl ordering | `setwpaparms` never touches `ic_psk`; only `disable_rsn` does |
| MIC / KDF / M2 construction bug | Faithful OpenBSD code, the same that works in itlwm |

### Refuted lead: WPA2/WPA3 transition mode (measured 2026-12-04)

The driver contains this, with the author's own comment:

> `// we don't really support WPA3, but we have announced we support WPA3 in card capability`
> `// function. so we fake it as WPA2 to support some WPA2/WPA3 mix wifi connection.`

That suggested macOS picks SAE on a transition AP while the driver runs a WPA2-PSK handshake, so
the MIC can never match. **The free test was run and the hypothesis does not hold.** airportd's own
log for the POCO F7 hotspot reports the AP's RSN IE off the air as:

```
security=wpa2-personal, rsn=[mcast=aes_ccm, bip=none, ucast={aes_ccm}, auths={psk}, mfp=no, caps=0xC]
```

Plain WPA2-PSK, CCMP, no PMF — and joining still fails. The AP is not in transition mode.

### Also refuted: the stale saved profile (tested 2026-12-04)

The **same log line** carried a second security value: the saved profile was still
`security=wpa3-transition`, stored 2026-12-03 21:35 when the hotspot *was* in transition mode.

**Tested:** profile deleted, radio power-cycled, network rejoined so macOS rebuilt the profile from
the current RSN IE. The new join reports `security=wpa2-personal` with no stale `match=[…]` clause —
and **still fails with `-3905`**, no keys, no IP. The mismatch was real but is not the cause.

**Both security explanations are now eliminated by measurement:** a genuinely WPA2-PSK AP, joined
from a genuinely WPA2-PSK profile, still cannot complete the handshake. What is left is the key
material the driver actually uses, which only the kernel log can show.

Still live and worth one clean retest: airportd logs a fresh private MAC per attempt
(`b6:fc:6d:70:14:b9`) while the interface stays on `48:bc:0e:50:e5:c4`.

Also measured: after a `-3905` join timeout the driver stays in `IEEE80211_S_RUN`, so airportd says
*"Already associated"* and backs off auto-join for ~8 minutes with no IP. Power-cycle the radio
before any retest, or the stale state carries over.

Full evidence, the supplicant-mode finding and the `ether_sprintf` logging trap: [WIFI.md](WIFI.md).

---

## What went wrong today (my errors, recorded plainly)

1. **Recommended `xcodes install --latest`** → Xcode 27, which is **arm64-only** and unusable on
   this AMD machine. Should have checked architecture first; **16.4** is the Intel-native choice.
2. **Binary-patched the driver's frame-dump cap** (64 → 512 bytes) to expose M2's MIC and RSN IE.
   The byte-level gates I wrote checked that I hit the right *bytes*, not that I understood the
   *semantics* — `r13d` is mutated inside the loop, so the latch's `min()` was not what I assumed.
3. **Two bugs in my installer**: `${PHYS%%s*}` stripped at the first `s` (the one in "di**s**k"),
   producing a nonexistent disk; and `--revert` used `ls -t` on a backup *directory*, which lists
   its contents — it **deleted the ESP kext and failed to restore it**. Both fixed; the ESP was
   restored byte-identical to the known-good build.
4. **Misattributed the crash to my patch.** `kextstat` UUIDs later proved the patched driver
   **never loaded on either boot**. The real cause was that `config.plist` had been reverted at
   23:53 by something outside this work, dropping all legacy entries — so the machine was running
   the old senmiko driver on the native stack.

**Resolution:** config entries re-applied (dry-run on a copy first), rebooted, and scanning
confirmed working again — legacy family `1200.12.2b1` and driver UUID `D525E618…` both verified.

**Lesson applied:** no further binary patching of this driver. The next change goes through a
source build, where the code can be read.

---

## Tooling built along the way

| Script | Purpose |
|---|---|
| `patch-io80211-legacy.py` | Applies the 4 Apple-family patches to a copy, gated on unique matches |
| `legacy-wifi-config.py` | `apply` / `revert` / `status` for the OpenCore kernel entries |
| `install-legacy-wifi.sh` | Stages the legacy stack onto the ESP, with verification gates |
| `phx-wifi-check.sh` | 7-section WiFi state check |
| `phx-wifi-scan.swift` | CoreWLAN scan (documents the Location Services caveat) |
| `decode-rtw89-eapol.py` | Reassembles frame dumps, decodes M2, compares RSN IEs |
| `phx-wifi-capture.sh` | Read-only bundle: `sudo dmesg` + ioreg + airportd join/security lines, taken together |
| `verify-rtw89-handshake.py` | Recomputes PSK → PTK → MIC offline and names the stage that diverges |
| `find-rtw89-dump-cap.py`, `patch-rtw89-dump-cap.py`, `install-rtw89-dump-cap.sh` | The dump-cap work — **reverted, not in use** |

Measurement traps worth remembering: a trailing `IOC_SCAN_RESULT return -1` is the end-of-list
sentinel, not a failure; `<redacted>` SSIDs mean Location Services redaction, not absence;
`codesign` does not change `LC_UUID`; driver logs use the prefixes `itlwm` (kprintf, `sudo dmesg`)
and `[rtw88 …]` (IOLog) — grepping for "AirportRTW" finds nothing.

---

## Honest bottom line

Scanning was a real, verified fix with a confirmed root cause. Joining is still unsolved. The
transition-mode explanation has now been **measured and eliminated** for the POCO F7 network; what
remains is the cause of the old driver's WPA2 handshake timeout. The stale-profile retest also
failed. The new driver migration above provides a route to testing both protocols on the same card.
