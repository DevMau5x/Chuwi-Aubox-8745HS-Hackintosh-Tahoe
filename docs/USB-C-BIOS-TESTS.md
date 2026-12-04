# BIOS tests for the USB-C / USB-audio fault — an ordered plan

Companion to [USB-AUDIO.md](USB-AUDIO.md). Written 2026-12-04 against the AMD CBS pages
photographed on the AuBox (FCH Common Options, Audio Configuration, the CBS index, and the
misc page with Above-4G MMIO / APIC / Dynamic LID).

## Read this first — what BIOS can and cannot reach

**The fault is not USB-C-specific.** USB-AUDIO.md §4: identical looping on USB-C *and* USB-A,
on XHC0 *and* XHC3. So options that only touch the Type-C port — USB4, PD, retimers, EC —
are unlikely to fix the audio loop. Don't start there.

What firmware controls that macOS on this machine cannot:

- CPU **C-state** entry and **DF (data fabric) idle** behaviour
- **USB PHY power-down and clock gating** inside the FCH
- **PCIe ASPM** on the GPP bridges that feed the xHCI controllers (GP17 → XHC0/1, GP19 → XHC3/4)
- whether the Type-C port sits behind the **USB4 router** at all

**Honest prior: low.** The signature is *deterministic* — `timeDiff` only ever reads 64/65/66
against a threshold of 64, first trip ~105 ms after every start (§2). Random latency from
C-states or ASPM would smear that spread. A systematic rate/scheduling fault fits better.
But none of the knobs below has actually been tested at firmware level, they are free, and
they are the only remaining host-side levers.

Two things in the "ruled out" list are weaker than they look, which is why this is worth doing:

- §4 ruled out CPU idle/PM using **`AMDRyzenCPUPowerManagement` + `ryzenidle=1`** — a *macOS-side*
  kext. That does not disable firmware CC6 or DF C-states. Test 1/2 below are a different lever.
- §5 ruled out "system-wide RT starvation" because the analog jack is clean. That correctly
  excludes CPU *scheduling* starvation. It does **not** exclude fabric/PHY/DMA latency: HDA has
  a deep FIFO and rides out a 100 µs stall; a 1 ms full-speed isochronous frame does not.

**Best non-audio reason to be in BIOS:** Test 5 (USB4 off) may unblock **USB-C DisplayPort video**,
which NOTES.md currently records as dead because the port is behind the USB4 router (`1022:1669`)
with no macOS driver. That is worth the reboot on its own.

## Before you touch anything

1. **Photograph every page you change**, including its current value. The BIOS is the only
   record of what it was.
2. **Never "Load Optimized Defaults".** UMA must stay **8G** or the 2 GB contiguous VRAM pool
   fails and drops to 512 MB (NOTES.md, GPU section). A defaults reset silently undoes the GPU work.
3. Leave **Above 4GB MMIO Limit = 40bit (1TB)** and Re-Size BAR exactly as they are. Those are
   GPU BAR settings; they have nothing to do with USB and lowering them risks the GPU.
4. **One change per boot.** Two at once and a pass tells you nothing.
5. Work out how you would **clear CMOS** on this board *before* you start. A setting that stops
   POST is otherwise a disassembly job.

## The measurement — run it after every boot

Plug the USB audio device in, let it enumerate, then:

```bash
./scripts/usb-audio-probe.sh baseline --restore
```

Replace `baseline` with a label for the BIOS state you just booted (`cstate-off`, `usb4-off`, …).
It plays a 6 s sweep, samples Apple's own `kControllerStatIOCount` around it, counts watchdog
restarts, prints a verdict and appends a row to `docs/usb-audio-probe-log.tsv`.

Judge by the **transfer rate**, not by ear — a partial improvement is inaudible but shows up
as a number:

| Rate | Restarts / 6 s | Meaning |
|---|---|---|
| ~1000/s | 0–2 | **fixed** |
| 500–900/s | a few | partial — worth pursuing |
| **~137/s** | **~38** | unchanged; this is the measured baseline |

Baseline captured on this machine before any BIOS change (2026-12-04, USB audio on XHC3, USBSpeed 1):
**979 transfers / 7.165 s = 137/s, 38 restarts, 104 watchdog trips, spurious IRQ 0 on all four
controllers.** Every later row is compared against that.

**Gotcha:** the xHCI BAR addresses get reassigned between boots — XHC0 was `@61000000` and XHC3
`@60000000` before the first BIOS change, and exactly the reverse after it. Never assume a fixed
address means a fixed controller; the probe resolves it from the live tree each run.

## Results so far

| # | Change | Rate | Restarts / 6 s | Verdict |
|---|---|---|---|---|
| — | baseline, no BIOS change | 137/s | 38 | FAIL |
| 1 | Global C-state Control = Disabled | 141/s | 38 | **no effect — reverted** |

Full rows in `usb-audio-probe-log.tsv`.

**The video stutter was NOT caused by this setting.** Video appeared to start freezing every
~500 ms around the same boot, and the shared-package-power-budget explanation was a guess.
It was wrong: the stutter persisted after the revert. The real cause is the **USB audio device loop itself**
— with the USB audio device as default output, every app's audio is slaved to the restarting stream, so video
pauses and resyncs with it. Measured: 107 `performStartIO` events / 299 watchdog trips in 2 min
with the USB audio device default, **0 events in 25 s** after switching to the analog jack. See
[USB-AUDIO.md](USB-AUDIO.md) §2. Global C-state Control is still worth leaving reverted — it
did nothing for audio — but it was never the video problem.

**Revised order after Test 1.** Global C-state Control is the strongest member of the
latency family, and it moved nothing. That drops the prior on its weaker siblings — Test 2
(Power Supply Idle), Test 3 (DF C-states) and Test 6 (ASPM) — which all work by the same
mechanism. So skip ahead to **Test 4 (FCH USB page)**, which is a *different* mechanism (the
controller's own clock/PHY domain rather than the CPU/fabric) and the most directly targeted
page you have, then **Test 5 (USB4 off)** for the independent USB-C video payoff. Come back to
2 / 3 / 6 only if 4 and 5 also do nothing.

## Test order

### Test 1 — Global C-state Control → **Disabled**  — TESTED, FAILED, REVERTED
**Where:** AMD CBS → CPU Common Options. On some Phoenix/Hawk Point builds it sits under
AMD CBS → Power Saving Configurations instead — that page is in your third photo.

**Why:** the classic Ryzen USB-dropout workaround. Deep CC6 exit latency stalls the fabric
long enough to miss 1 ms isochronous frames. It is the only knob here with a documented track
record against USB dropouts on AMD.

**Outcome (2026-12-04):** audio unchanged at 141/s. Reverted. The video stutter noticed at the
same time turned out to be unrelated — see above. **Do not re-try this one**, and treat its
weaker siblings (Tests 2, 3, 6) as low-priority — see the revised order above.

### Test 2 — Power Supply Idle Control → **Typical Current Idle**
**Where:** AMD CBS → CPU Common Options, or NBIO Common Options → SMU Common Options.
Put Global C-state Control back to Auto/Enabled first so the two tests stay separate.

**Why:** the other half of the same known fix. "Low Current Idle" lets the SoC drop into a
deeper idle state that some USB controllers do not wake from cleanly.

### Test 3 — Power Saving Configurations (the page in your photo)
Open it and look for, in rough order of interest:

| Look for | Set to |
|---|---|
| DF C-states / Data Fabric C-State | Disabled |
| S0i3 / Modern Standby support | Disabled |
| DF Pstate / Fabric P-state | Disabled |
| anything naming USB or PHY power | Disabled |

**If the names don't match, photograph the page and send it back** — I'll pick the exact entries
rather than have you guess. Same for the USB page in Test 4.

### Test 4 — FCH Common Options → USB Configuration Options — **NOT AVAILABLE on this BIOS**
Photographed 2026-12-04. The page contains **only controller and port enables**, no PHY
power-down and no clock gating:

| Entry | Value |
|---|---|
| USB0 controller enable | Auto |
| USB1 controller enable | Auto |
| USB0 / USB1 / USB2 / USB3 **2.0 port enable** | (per-port) |
| USB0 / USB1 / USB2 / USB3 **3.1 port enable** | (per-port) |

So the knob this test was written for **does not exist here**. Nothing to disable. The per-port
enables could force the USB audio device onto a different root port, but §4 already tested different ports
and both controllers with identical results — no reason to spend a boot on it.

### Test 5 — USB4 **RT1 Router Enable → Disabled**  *(the USB-C video test)*
**Where:** FCH Common Options → **USB4 Configuration Options**. Photographed contents:

| Entry | Current value |
|---|---|
| USB4 pre-CM Enable | Auto |
| USB4 RT0 → **RT0 Router Enable** | **Disabled** (already off) |
| USB4 RT1 → **RT1 Router Enable** | **Enabled** ← change this one |
| USB4 RT1 → RT1 PCIe Tunnel | Auto |

**RT1 is the only active router**, which matches the single NHI (`1022:1669`) macOS sees.
Set **RT1 Router Enable = Disabled**. Optionally also USB4 pre-CM Enable = Disabled.

**Why for audio:** low prior — USB-A fails identically, so the Type-C path is not the cause.
**Why anyway:** with the router off, firmware may route the Type-C **DisplayPort alt-mode
straight to the APU** instead of through the USB4 router. That is the one configuration in
which USB-C video could start working on macOS. Check DP-over-USB-C after this boot even if
the audio number does not move.

**Cost:** you lose USB4/TBT tunneling. Reversible. **This is the next test to run.**

### Test 6 — PCIe ASPM → **Disabled**  *(low priority)*
**Where:** AMD CBS → NBIO Common Options (look for "ASPM", "Native ASPM", "PCIe ASPM Support"),
or the board's own Advanced → PCIe/PCI/PnP page. Not yet photographed.

**Why:** L1/L1.2 on GP17/GP19 adds exit latency in front of every xHCI DMA read. macOS has no
ASPM boot-arg on AMD, so BIOS is the only place to turn it off. Same latency family as the
failed Test 1, so the prior is now low.

### Test 7 — I3C/I2C **3 Enable → Disabled**  *(exclusion test, last)*
**Where:** FCH Common Options → I3C/I2C Configuration Options. Photographed contents:
controllers **0, 1, 2 = Auto**, controller **3 = I2C Enabled**. Only #3 is actually on, which
matches the single `I2CD` (AMDI0010) ACPI device on IRQ 6.

**Why:** the cheap exclusion of the §9 IRQ hypothesis, done in firmware instead of an SSDT
`_STA` patch. Evidence against it is strong (spurious count 0 on all controllers), so this is
a tidy-up, not a likely fix.

**Risk, and why it is last:** the **USB-C PD controller may live on that I2C bus**. If the Type-C
port stops enumerating devices after this change, revert immediately.

### Photographed and not useful
- **Uart Configuration Options** — Uart 0–4 Enable, all Auto. Unused debug UARTs.
- **SPI Configuration Options** — HFP Enable, HID Enable, HID2 Enable, all Auto. Leave alone.

### Also cheap, if the page happens to expose it
**Spread Spectrum / SSC → Disabled.** A clock-domain knob costing nothing. It cannot explain a
86% transfer shortfall (§5 measured the frame counter at exactly 1/ms), so treat it as a
30-second extra, not a candidate.

## Leave these alone — they are in your photos but cannot affect USB

| Option | What it actually controls |
|---|---|
| **NB Azalia / Audio IOs (`ACP_PIN_CONFIG`)** | The onboard HDA + ACP/PDM/I²S/SoundWire pin mux. USB audio never touches it. Changing it risks the **working** analog jack. Keep Auto. |
| Above 4GB MMIO Limit (40bit) | GPU BAR window. Leave it. |
| Wireless LAN Recovery / Bluetooth PLDR / Wireless Button | WiFi/BT reset and rfkill plumbing. |
| 5V_S5 voltage | ANPEC PSA rail selection. |
| AMD KVM Mouse Protocol | BMC/KVM mouse emulation. |
| Processor Aggregator Device | ACPI aggregation device; already Disabled, fine. |
| APIC Software Enable | Leave **Enabled**. |
| Dynamic P3T limit / Dynamic LID | Package-power tracking and lid behaviour. |
| HDMI 3.0G Tx SLEW | HDMI signal integrity — relevant to the HDMI 2.0 problem, not USB. |
| ACPI Power Button Method | Power-button programming model. |
| SPI Configuration Options | The boot flash itself. Do not touch. |
| Ac Power Loss / Uart Configuration | Power-restore policy and debug UARTs. |

## If all seven come back unchanged

Stop spending reboots on BIOS and go back to USB-AUDIO.md §10, in that order:

1. **Use either confirmed working USB connection** — direct Chuwi USB-A → USB-C audio or
   the Apple Keyboard Hub. See [USB-AUDIO.md](USB-AUDIO.md#10-working-connections-and-usb-c-file-transfers).
2. A High-Speed / class-2 USB DAC.
3. A PCIe/M.2 Renesas or ASMedia controller card.

And one software gap worth closing before concluding the host is unfixable: **`wujiexhci=0`
(native MSI) was never actually measured for audio** — the machine destabilised before a
measurement could be taken (§4). "Interrupt mode ruled out" therefore rests only on the
INTx-vs-polling comparison, not on a clean native-MSI run.
