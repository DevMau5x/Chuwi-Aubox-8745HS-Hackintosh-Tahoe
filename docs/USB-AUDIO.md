# USB audio on the Chuwi AuBox 8745HS

**Current status.** The ring 2 work-loop change restored clean D3V playback on direct USB-C and USB-A with an adapter on Tahoe build `25G342`. See §15. The earlier unmodified direct-port runs produced distortion or repeated restarts.
With the earlier direct USB-C connection, the USB audio device stream restarted about every **200 ms**. A live
USB → analog → USB comparison reproduced **35 watchdog-driven restart requests per USB run**
and **zero on analog** (§2). This explains why video pauses when routed to the USB audio device. The prior
in-kernel `AppleUSBAudio` test also looped, so the leading suspect is a path shared by both
drivers, including full-speed isochronous scheduling or completion handling. The exact failure
point is still open (§3). Through the keyboard hub, the first stream stayed up for **62.5 s
with zero watchdog restart requests** (§10). The analog jack also works.

Investigated December 3–6, 2026. The USB audio device itself is confirmed good on another machine.

---

## 1. Device and driver stack

| Fact | Value |
|---|---|
| USB IDs | `0x08bb:0x2704` — TI/Burr-Brown **PCM2704-class** |
| `bcdUSB` | `0x0110` (USB 1.1) |
| Speed | `USBSpeed = 1`, `UsbLinkSpeed = 12000000` → **Full-Speed** |
| Class | audio class-1, isochronous, **adaptive** (`feedbackDelayMS 0`, no feedback EP in use) |
| Format | 48 kHz, 16-bit, 2 ch, `bytesPerFrame 4` |
| `lockDelayMS` | 24 |
| Kernel nub | `AppleUSBAudioControlNub` (`com.apple.driver.AppleUSBAudio`) |
| Actual driver | **`usbaudiod`** — `/System/Library/Audio/Plug-Ins/usbaudio.bundle`, runs as `_coreaudiod` |

Tahoe moved USB audio out of the kernel. `AppleUSBAudio.kext` (860.2) is still shipped **and loaded**,
but the daemon owns the device unless told otherwise. Two ways to select the kext path:

- boot-arg **`usbaudio_useKEXT=1`** (global)
- IORegistry property **`InhibitAudioClassDriver`** on the device nub (per-device, see §6–7)

With the kext path active, `usbaudiod` does not run and the nub chain becomes
`AppleUSBAudioDevice → AppleUSBAudioEngine → AppleUSBAudioStream`. The kext also publishes
**32 / 44.1 / 48 kHz**, where the daemon publishes **48 kHz only**.

## 2. Failure mechanism (measured, reproducible)

Every cycle, identically:

```
performStartIO startIO
  ...~100 ms later...
AUAStream_safeguardAgainstDelays  timeDiff 64, threshold 64
AUAStream_safeguardAgainstDelays  timeDiff 65, threshold 64
AUAAudioDevice_requestConfigurationChange  safeguardAgainstDelays(...)  AUASDCore/Stream.swift:756
performStopIO stopIO
performStartIO startIO      ← repeats
```

Across four independent 6-second sweep runs:

| Run | Restarts | Watchdog trips |
|---|---|---|
| 1 | 35 | 68 |
| 2 | 37 | 67 |
| 3 | 35 | 68 |
| 4 (USB audio only) | 38 | 66 |

Run 3 timing: cycle **min 128 / median 200 / max 304 ms**; start → first trip
**min 85 / median 105 / max 111 ms**. `timeDiff` only ever reads **64, 65, 66** against a threshold of
**64**. The first watchdog trip is highly repeatable.

**Real-world confirmation (2026-12-04, YouTube).** The symptom can *sound* different — "small pauses"
rather than an obvious loop — without anything having changed. Measured during normal video watching:
82 restarts / 157 watchdog trips, all inside **one 15.5 s burst at 5.2 restarts/s**, i.e. the same rate
as the synthetic sweep. The controller counter rose by **137/s** against the 136/s baseline.
`lockDelayMS` was still 24 and spurious interrupts still 0. The low average over a long
window is just silence between videos.
Interpretation (not measured): each cycle drops ~170 ms and replays ~26 ms, which reads as a gap on
speech and as a repeating fragment on sustained tones. **Do not treat a change in how it sounds as
evidence of a change in the fault — re-measure the restart rate and transfer rate instead.**

**This stalls video playback too, system-wide.** Whenever the USB audio device is the **default output**,
every app's audio is slaved to the restarting stream, so browser and QuickTime video visibly
pauses and resyncs a few times a second — it looks exactly like a GPU or decoder fault.
Measured 2026-12-04: with the USB audio device default, **107 `performStartIO` events and 299 watchdog trips
in 2 minutes**; **0 events in the 25 s** after switching the default output to the analog jack.

**Controlled retest on macOS 26.7.3 (25G342), 2026-12-04.** The USB audio device was attached directly to
`XHC3` at 12 Mb/s throughout. Each run played the same six-second local WAV via `afplay`.
The original default output (USB audio) was restored after the test.

| Output | Elapsed | XHC3 I/O count delta | Stream starts | Watchdog restart requests | Median start interval |
|---|---:|---:|---:|---:|---:|
| USB audio | 7.006 s | 963 (137.4/s) | 36 | 35 | 200 ms |
| Analog (内建输出) | 6.957 s | 0 | 0 | 0 | — |
| USB audio, repeat | 6.985 s | 964 (138.0/s) | 36 | 35 | 200 ms |

Both USB runs logged 67 watchdog threshold warnings. The restart-request count is the number
of `requestConfigurationChange safeguardAgainstDelays` events. Playback used a local WAV,
so the same failure occurs without a browser, network source, or video decoder.
Use **System Settings → Sound → Output → 内建输出** to select the analog jack.

## 3. What the controller counter measures

Apple's per-controller I/O counter (`ioreg -rc AppleUSBXHCIPCI -l` → `controller-statistics` →
`kControllerStatIOCount`), sampled around playback, with the analog jack as a control:

| Output | XHC3 IO delta | Rate |
|---|---|---|
| **USB audio** | 903 over 6.64 s | **136/s** |
| analog (control) | **0** | 0/s |

The USB audio device stream produces a repeatable controller signature. A full-speed USB frame is 1 ms.
Comparing that frame rate with `kControllerStatIOCount` requires knowing which events increment
the counter. This controller-wide measurement includes activity such as stream setup and
teardown and cannot identify the number of successful audio packets, the fraction lost, or
where progress stopped. Per-frame completion status or an on-wire USB capture would help
distinguish scheduling failure, late completion, and delayed event delivery. [Apple's
isochronous I/O API](https://developer.apple.com/documentation/iousbhost/iousbhostpipe)

The one kernel error seen on the kext path was:

```
HALS_IOA1Engine::EndWriting: got an error from the kernel trap, Error: 0xE00002EE
```

`0xE00002EE` = **`kIOReturnIsoTooOld`** — *"isochronous I/O request for distant past!"*
(verified in `IOKit.framework/Headers/IOReturn.h:150`). It fired once at stream teardown.
The live daemon logs also show `0xe0005109` around stop/start. The local SDK identifies this
as `kUSBHostMessageInterfaceAlternateSetting`, an interface-setting notification.

## 4. Everything tried (and outcome)

| Change | Outcome |
|---|---|
| `usbaudio_useKEXT=1` (in-kernel driver) | **Tested. Still loops.** 0 watchdog trips only because the kext has no such watchdog; audio unchanged |
| `wujiexhci=0` (native MSI) | **Destabilises the machine.** Booted 23:37 and 23:48; GPU bring-up hung and latched itself off. No audio measurement taken. **Do not use** |
| `wujiexhci=1` INTx vs `phxkick` polling | The current setup runs both. Their effect on ring 2 service has not been isolated (§14). |
| `AMDRyzenCPUPowerManagement` + `ryzenidle=1` | Ruled out earlier; removed from the EFI |
| 44.1 vs 48 kHz | Not a real variable — the daemon publishes 48 kHz only |
| Codeless quirk kext (`ForceLargeLockDelay`, `latencyOverride`) | **Properties injected successfully; zero effect.** 35 restarts/10 s, `lockDelayMS` still 24, no override log. Wrong keys — see §6. Kext removed |
| Different ports / controllers | Same on USB-C and USB-A, XHC0 and XHC3 |

## 5. Checks of other causes

- **TSC / timebase.** `machdep.tsc.frequency = 3792877726` against a 3.8 GHz base clock. The USB frame
  counter advanced **864 frames in 864 ms** — exactly 1/ms. Microframe timestamp correlation error
  (`USBFrameTimeCorrelater`) was **611 ns and 6397 ns** against a 125 µs microframe. Clock correlation
  is healthy; `timestamping = polling` (no hardware timestamping on this controller).
- **Sync-type mismatch.** No `synchronization-type-mismatch` / `unsupported-synchronization-model`
  events; `feedbackDelayMS 0` throughout. The sync-mode quirk family is not applicable.
- **System-wide RT starvation.** The analog HDA path is clean throughout. USB-specific
  scheduling or interrupt latency remains possible.
- **Spurious interrupts.** `kControllerStatSpuriousInterruptCount = 0` on **all four** controllers,
  before and after playback.

## 6. The injectable override keys (reusable)

`usbaudiod` logs `found IOService override property <key>, value <…>`. The lookup is a Swift
string-interpolation switch at **`0x10002781c`**; its cases give the **complete** injectable set:

| Key | Effect |
|---|---|
| `InhibitAudioClassDriver` | fall back to the in-kernel AUA driver for this device |
| `IOAudioEngineIsHidden` | hide the device from the HAL |
| `IOAudioEngineInputSampleLatency` | reported input sample-latency offset |
| `IOAudioEngineOutputSampleLatency` | reported output sample-latency offset |

**None controls buffer depth, transfer-block count, or the safeguard threshold.** The latency keys
shift a reported sample offset, not how many transfers are issued.

Two independent host-stack properties are present in the running build's boot kernel
collection. `IOUSBHostInterface::start` checks `UsbHostControllerPersistFullSpeedIsochronous`
before a full-speed interface path. The SDK describes this Boolean as reducing commands
related to full-speed isochronous endpoints. `AppleUSBXHCIPCI::start` reads the numeric
`UsbHostControllerIsochronousRMBS` property, documented as a bus-stall constraint in
nanoseconds. Both are absent from the live `XHC3` node. Their effective defaults, suitable
injection point, and impact on the USB audio device loop are unverified. The first is a candidate for
testing endpoint persistence. The second requires understanding the PCI bus-stall policy
before choosing a value.

**Trap for future work:** names like `ForceLargeLockDelay`, `ForceAsyncAdaptiveOutput`,
`ForceImplicitFeedback`, `ForceSuperLargeLockDelay`, `ReduceNominalFeedbackTransfers`,
`latencyOverride`, `SyncOutputCompensation` appear in the binary but live in
**`__TEXT,__swift5_reflstr`** — Swift *reflection* metadata, i.e. field names of a compiled-in quirk
table keyed by VID/PID. They are **not IORegistry keys** and injecting them does nothing. Verify a
candidate key is in `__TEXT,__cstring` before building anything.

## 7. Codeless quirk-injection template (proven to work)

Apple's own `AppleUSBHostMergeProperties` (inside `IOUSBHostFamily.kext/Contents/PlugIns`, v1.2)
merges properties into a matched nub by VID/PID. A plist-only kext can borrow it — same pattern as
`UTBDefault.kext`. Verified: the properties did appear on the USB audio device's `IOUSBHostDevice` nub.

```xml
<key>IOKitPersonalities</key><dict>
  <key>Device quirks</key><dict>
    <key>CFBundleIdentifier</key><string>com.apple.driver.AppleUSBHostMergeProperties</string>
    <key>IOClass</key><string>AppleUSBHostMergeProperties</string>
    <key>IOProviderClass</key><string>IOUSBHostDevice</string>
    <key>idVendor</key><integer>2235</integer>   <!-- 0x08bb -->
    <key>idProduct</key><integer>9988</integer>  <!-- 0x2704 -->
    <key>IOProviderMergeProperties</key><dict>
      <key>InhibitAudioClassDriver</key><true/>
    </dict>
  </dict>
</dict>
<key>OSBundleLibraries</key><dict>
  <key>com.apple.driver.AppleUSBHostMergeProperties</key><string>1.2</string>
</dict>
```

Notes from doing it:
- No executable, so **`kextstat` will not list it** — that is not a failure. Check the nub properties.
- `kmutil load -p` requires **root:wheel ownership** on the bundle; stage a root-owned copy rather
  than chowning the repo copy.
- Merge happens at **device enumeration** — replug the device after loading.
- A live `kmutil load` is cleared by a reboot; nothing persists unless installed to the ESP.

## 8. OpenCore NVRAM trap — `boot-args` edits are silently ignored

With **`NVRAM → WriteFlash = True`**, `boot-args` persists in flash, and OpenCore's **`NVRAM → Add`
only sets a variable that is not already present**. This config lists `csr-active-config` and the
bluetooth keys under `NVRAM → Delete` but **not `boot-args`** — so editing `boot-args` in
`config.plist` has **no effect**. A full reboot was wasted this way before it was noticed.

Two ways forward:
- add `boot-args` to `NVRAM → Delete` for GUID `7C436110-AB2A-4BBB-A880-FE41995C9F82`, or
- write it directly: `sudo nvram boot-args="…"` (SIP is disabled here, `csr-active-config 0x87f`).
  The same skip rule then *preserves* the value across boots.

Always verify with `nvram boot-args` after rebooting, not by assuming the plist took effect.

**Also:** `log` is a **zsh builtin**. Plain `log show …` silently returns nothing — use
**`/usr/bin/log`**. Several early log queries looked empty for this reason.

## 9. Serial IO / IRQ hypothesis — no supporting evidence

The board does expose AMD's Serial IO block, on legacy ISA IRQs:

| ACPI device | HID | `_STA` | IRQ |
|---|---|---|---|
| `I2CD` | AMDI0010 (I2C) | 255 | 6 |
| `GPIO` | AMDI0030 | 15 | 7 |
| `PPKG` | AMDI0052 | 15 | — |

The theory (shared level-triggered INTx + IRQ 7 spurious interrupts starving isochronous events) is
plausible in principle, but **`kControllerStatSpuriousInterruptCount` is 0 on all controllers**, so
there is no positive evidence. Disabling these unused devices via an SSDT `_STA` patch is cheap and
would *exclude* the hypothesis; it is not a likely fix.

## 10. Working connections and USB-C file transfers

On 2026-12-04 the user confirmed clean playback with a **USB-A to USB-C data cable** from
the Chuwi to the USB audio device. IORegistry confirmed the USB audio device attached directly to `XHC0` at
`60200000`, alongside the keyboard hub. This shows the hub is optional on the working
USB-A port. The earlier direct USB-C audio failure remains unexplained.

### Receiver dependency and software test

The USB audio device was attached directly to `XHC0`. The mouse receiver was attached
through the keyboard hub on the same controller. One capture showed the first audio
watchdog restart about 236 ms after receiver removal, followed by 14 restart requests
in total before the receiver reconnected. The audio stream then stayed open for 11.7 s
without another watchdog request. The keyboard-hub audio path was verified earlier
with no separate receiver-out control.

The experimental `AuBoxXhciAudioTest` kext loaded, found `XHC0`, and detected active
playback. It reported 94,136 misses and zero signals. The test did not reach Apple's
interrupt handler, so it leaves the interrupt timing hypothesis unresolved. The
repository EFI excludes the experimental kext. The SSD experiment can be disabled
by restoring its saved `config.plist.pre-xhci-audio-test` and rebooting.

The Chuwi's USB-C port is expected to work with ordinary USB storage. Storage uses bulk
transfers with retries, while the USB audio device uses time-sensitive isochronous transfers. No
external drive was connected for a file-copy test. [Apple USB transfer types](https://developer.apple.com/library/archive/documentation/DeviceDrivers/Conceptual/USBBook/USBOverview/USBOverview.html)

The user confirmed clean playback through the Apple Keyboard Hub on 2026-12-04. IORegistry
showed `XHC0 → Keyboard Hub (480 Mb/s, bDeviceProtocol=1, single TT) → USB audio device (12 Mb/s)`.
The first logged stream on that path ran for **62.5 s with zero watchdog restart requests**.
The hub handles full-speed traffic downstream and xHCI schedules high-speed split
transactions upstream. The working hub is on `XHC0`. The hub path on the Chuwi's USB-C port
still needs a test. [xHCI specification](https://www.intel.la/content/dam/www/public/us/en/documents/technical-specifications/extensible-host-controler-interface-usb-xhci.pdf#page=43)

1. **Use a hub on the Chuwi USB-C port.** For a test with the existing keyboard, leave the
   USB audio device plugged into the keyboard and move the keyboard's upstream plug to the Chuwi USB-C
   port through a USB-C to USB-A data adapter. For a permanent setup, try a USB-C hub or dock
   with a 480 Mb/s USB 2.0 hub path and a USB data port for the USB audio device. Confirm with
   `ioreg -p IOUSB -w0` that the USB audio device appears below the hub. A direct cable from the Chuwi
   to the USB audio device leaves the transaction translator out of the path.
2. **Compare a second OS on the same AuBox, if available.** Keep the USB audio device, cable, and direct port
   constant. Clean playback in Linux or Windows would favor the macOS/controller interaction.
   A similar failure would raise the priority of firmware, controller, and physical-link causes.
3. **Test another USB audio endpoint if available.** A second full-speed USB Audio Class 1
   device tests whether the symptom generalizes beyond the USB audio device. A verified high-speed USB DAC is
   a separate possible workaround.
4. **Test the endpoint-persistence property** (§6) on a recoverable test boot after confirming
   the injection path. Use the same cable, controller, and audio format.

## 11. Reproducing the measurements

`scripts/set-default-audio.m` routes output without opening System Settings:

```bash
clang -fobjc-arc -framework Foundation -framework CoreAudio \
      -o /tmp/set-default-audio scripts/set-default-audio.m
/tmp/set-default-audio list
/tmp/set-default-audio set "<USB audio device name>"      # or: set "内建输出" to restore the analog jack
```

Play a rising sweep and count watchdog-driven restart requests:

```bash
afplay /path/to/sweep.wav
/usr/bin/log show --last 15s --debug --info --predicate 'process == "usbaudiod"' --style compact \
  | rg -c 'requestConfigurationChange safeguardAgainstDelays'
```

Sample `kControllerStatIOCount` for the USB audio device's controller before and after playback, then repeat
with the analog jack as a control:

```bash
ioreg -rc AppleUSBXHCIPCI -l | grep -E '\+-o XHC|kControllerStatIOCount'
```

A successful hub test needs continuous playback and no watchdog-driven restart requests during
a sustained run. Use the probe's controller-rate numbers for comparison. Its automatic verdict
uses an assumed healthy counter rate, which still needs a measured healthy baseline. On `XHC0`,
keyboard and receiver traffic can add to the count, so take a fresh analog control there.

## 12. ADAM Audio D3V and the xHCI event rings

On December 5, 2026, macOS 26.7.3 (25G342) recognized the D3V at `08bb:2704`, USB
full speed (12 Mb/s), with stereo output at 48 kHz. A Core Audio test sent the same
low-level 48 kHz signal to each selected device for 20 seconds. The keyboard and
mouse receiver stayed on the `XHC0` keyboard hub throughout. Replugging to USB-C
made the D3V the system default, and audio was already active before the test tone
started there. [ADAM Audio D3V specifications](https://www.adam-audio.com/en/desktop/d3v/)

| Path | Observation | Controller I/O count delta during test |
|---|---|---:|
| Direct USB-A on `XHC0` (`1022:15b9`) | One stream start, zero restart requests, and 310 near-threshold messages at 63/64 | 3,526 on XHC0 |
| Built-in output | Zero USB audio stream starts or restart requests | 844 on XHC0 |
| Direct USB-C on `XHC3` (`1022:15c0`) | 112 restart requests across a 23-second burst around the test, with a median spacing of 208 ms | 2,709 on XHC3 |

On USB-C, all 112 restart requests were accompanied by an abort of eight requests
on endpoint `0x02`. The aborts measure the teardown performed during recovery.
The logs expose no underlying xHCI Missed Service completion code. The comparison
also changes controller and connection, so it leaves the exact failing layer open.

### What the installed driver does

Static inspection of the local 25G342 boot kernel collection verified that
`AppleUSBXHCI::start` allocates three interrupters on the generic PCI path.
`filterOccurred` treats interrupter index 2 specially, and
`isochronousFilterInterrupt` reads that ring directly. An isochronous descriptor
construction path sets the Interrupter Target field to 2. A primary-interrupter
experiment would also need to preserve the isochronous filter and completion
handoff. The Strix Point report measured delayed consumption on ring 1 with an
older macOS build. Ring 2 latency on this AuBox remains unmeasured.
[Strix Point xHCI investigation](https://github.com/thanhnndev/ga403wm-hackintosh/blob/main/docs/USB-XHCI-LAG.md)

The system had both workaround kexts loaded, with `phxkick=1000` and
`wujiexhci=1`. IORegistry still reported MSI on both PCI providers. The kext
presence and boot arguments alone do not establish which path delivered audio
interrupts. The Linux AMD quirk changes long IN service intervals for a
high-speed scheduling defect on older controller IDs. The D3V runs at full
speed and both AuBox PCI IDs fall outside that patch's device list.
[Linux xHCI quirk commit](https://kernel.googlesource.com/pub/scm/linux/kernel/git/stable/linux-stable-rc.git/+/cbc889ab0122366f6cdbe3c28d477c683ebcebc2)

### PhoenixXHCIDiag

Build the experimental x86_64 kext with the Tahoe SDK and Command Line Tools.

```bash
./tools/phoenix-xhci-diag/build.sh "$HOME/phoenix-xhci-diag-build"
```

The personality targets `XHC3` by default. It checks the provider's AMD PCI ID
and samples read-only xHCI runtime registers for rings 0 through 2 at a nominal
5 ms interval for five minutes after attachment. It publishes the sampled
interrupt enable and pending bits, event ring dequeue pointer changes, longest
observed busy run and sampler gaps. The controlled comparison is between an
idle interval and playback on XHC3. A separate XHC0 run requires changing
`ControllerName` in the source plist and rebuilding.

```bash
ioreg -r -c PhoenixXHCIDiag -w0 -l
```

Save snapshots before and after the tone. Compare ring 2 dequeue changes and busy
time with rings 0 and 1 while checking the audio daemon's restart log. The
sampler observes register state at discrete intervals. Short interrupt pulses,
dequeue advances between samples and posted events without a dequeue advance
can escape detection. It does not read controller DMA memory or expose transfer
completion codes. A long busy run while other rings advance would support a
ring-specific service delay. To prove where the delay starts, follow up with a
trace that can correlate endpoint submission, event posting and service.

If macOS asks for a restart during `kmutil load`, the root-owned source bundle
must remain available on a persistent path through the reboot. macOS removed
the first staged copy from `/private/tmp` during reboot, so that attempt never
attached. Check both `kmutil showloaded` and the IORegistry report before
interpreting the audio test.

The second attempt preserved v1.0.1 across reboot and macOS added it to the
auxiliary kernel collection. A load request using the bundle path then started
the binary, but IOKit reported zero `PhoenixXHCIDiag` instances. This run
produced no event ring counters. The v1.0.2 source reads the enumerated PCI IDs
from IORegistry and logs failures when it cannot acquire the work loop, map
BAR0 or arm the timer. It has passed build, signature and dependency checks.
Hardware attachment still needs verification.


## 13. Fast-loop distortion without a stream restart

After reboot and a fresh enumeration on direct USB-C (`XHC3`), the user reported
a rapid looping or distorted sound similar to direct USB-A. A 20-second
playback test on the already-running stream produced zero restarts over the
capture window. It logged 355 delay warnings, 353 with `timeDiff 63` against
threshold 64. The median interval between warnings was 64 ms.

The log places the transition at 17:33:35 local time. Repeated watchdog
restarts continued after reboot and after the diagnostic load. The final
request was at 17:33:35.205, the port then powered off, and the D3V
enumerated again at 17:33:35.881 on the same XHC3 port. The new stream
opened at 17:33:36.005 and stayed open while logging the 63/64 warnings.

A separate run after other playback was paused sent six different one-second
notes with one-second gaps at 48 kHz. It produced one stream start and one
stop, zero watchdog restart requests, and 195 delay warnings (190 at
`63/64`, with the same 64 ms median interval). The only endpoint abort in
that run was at the final stream stop. The listener reported distorted notes
and silent gaps. The audible fault was present within the running stream,
with no continuous background loop during the one-second gaps.
XHC3's aggregate I/O count increased
by 1,580 over 12.725 s. The counter measures controller activity and cannot
establish which audio payloads reached the speaker or whether it played
repeated samples.

The earlier direct USB-A run on XHC0 with the receiver present showed the
same steady warning cadence. The earlier direct USB-C failure crossed the
threshold repeatedly and restarted around every 208 ms. Together these
measurements support a persistent USB audio service delay in the stream-open
state as well as a more severe state that triggers resets. The shared
signature leaves host scheduling, event handling and the D3V playback path
open pending a transfer-completion or acoustic capture.

The diagnostic binary was loaded but still had no sampler instance in
IORegistry. The disappearance of restart requests cannot be attributed to
the sampler, and the zero spurious-interrupt counter does not count
interrupts that might have been missed.


## 14. Live xHCI trace confirms transfer ring underruns

A 20-second DTrace window on the direct USB-C D3V captured a 12.6-second
six-note run. The trace ran at Apple's isochronous transfer event
handler, filtering to endpoint ID 4 (endpoint `0x02 OUT`, slot 1).
The stream started once and stopped once, with zero restart requests.

| Completion | Count |
|---|---:|
| Success (1) | 12,200 |
| Ring underrun (14) | 197 |
| Stopped (26) | 1 |

A ring underrun means the host controller reached a scheduled OUT service
opportunity with an empty transfer ring. The 197 underruns over this run
correspond to about one per 64 ms, matching the audio daemon's warning
cadence. Every full second during playback contained either 945 or 1,008
events, both multiples of 63. That pattern suggests completions are
processed in batches. This locates a data-delivery fault at the USB host
controller boundary. The trace does not show why the ring wasn't
replenished in time.
[xHCI completion code definitions](https://docs.rs/xhci/latest/xhci/ring/trb/event/enum.CompletionCode.html)

A separate live counter run measured six interrupts counted by WujieXhciIntx
during 12 seconds of idle and seven during the interval containing the
same playback test. XHC3's I/O count was unchanged during idle and
increased by 1,576 during the playback interval. WujieXhciIntx's counter is
global and only measures interrupts handled by that particular workaround.
It cannot measure all interrupt delivery on XHC3.

Static inspection confirmed that PhxXhciKick calls the interrupt event
source's `signalInterrupt()`, which wakes Apple's work-loop action.
On this Tahoe build, the separate `isochronousFilterInterrupt` function
drains ring 2 before the action processes those completions. The trace
counted 241 filter calls versus 72,822 action calls across controllers.
Those are call counts across the full window, including idle time.
A second run observed 196 ring underruns. Of the 195 gaps between them,
194 were exactly 64 ms and one was 72 ms, at millisecond resolution.
Of the 198 milliseconds containing completion events, 194 contained 63
events. The 1,577 isochronous request submissions also clustered in bursts
about 64 ms apart. At 195 of the 196 underruns, the previous request
submission occurred 32.768–65.535 ms earlier. This is consistent with the
queue draining and being refilled in bursts.

The installed driver's `isochronousFilterInterrupt` checks the ring's
Event Handler Busy bit before it reads the ring. Simply calling the
work-loop action more often cannot shorten the notification interval.
Apple's isochronous descriptor code can inhibit interrupts on individual
frames via the Block Event Interrupt flag. The measurements have yet to
distinguish whether the 64 ms spacing starts with descriptor interrupt
selection or with the controller's interrupt delivery. A direct-port fix
must keep the transfer queue supplied before it empties. Verify it by
repeating the note test with clean audio and zero recurring code-14 events.


## 15. Work-loop servicing eliminates the underruns on the test SSD

On December 6, OpenCore applied the first experiment, which requested an
interrupt on isochronous USB frame boundaries. Both direct ports still
distorted and logged the same 64 ms pattern. The second experiment replaced
that entry and runs the isochronous filter during the existing work-loop
cycle. It skips the filter's Event Handler Busy early exit so the ring
reader can check its cycle bit even between hardware interrupts. The
driver retains its active-state checks and ring synchronization.

OpenCore applied the second entry once on the SSD boot. The D3V was attached
directly to `XHC0` at 12 Mb/s via the USB-A adapter. The user reported clean
playback. During the same six-note test, DTrace counted 12,536 successful
completions on endpoint `0x02 OUT`, zero ring underruns, and one stopped
completion at teardown. Completions typically arrived in batches spaced
10–11 ms apart. The USB audio daemon logged one start, one stop, zero delay
warnings, and zero restart requests.

The same six-note playback test also sounded clean on direct USB-C
(`XHC3`, 12 Mb/s). The daemon logged zero delay warnings and zero restart
requests during the run, and the controller I/O count advanced by 1,581.
The direct USB-C test used the audio logs and the listener's report.
The per-transfer completion trace was captured on USB-A.

The repository EFI ships the same enabled patch as the test SSD. OpenCore
matches Darwin `25.6.0` and the verified byte pattern. The accompanying
generator checks the full boot kernel collection hash and macOS build
`25G342` before it writes a separate config. Disable the entry before booting
another macOS build until the branch targets and playback have been
validated there.

The fix applies to the isochronous work loop for the controller, without a
speaker-specific USB ID. The current result covers this AuBox, this macOS
build and the D3V. To revert or isolate a regression, disable the
`AuBox 25G342` xHCI entry in OpenCore's `Kernel → Patch` or restore your
pre-change OpenCore config, then reboot.

## 16. Experimental ring readiness check

The verified SSD fix attempts to drain ring 2 on every existing work-loop
cycle. The optional readiness check inspects the next event's cycle bit
under Apple's isochronous spin lock. It skips the dequeue and completion
path when the event is unavailable and the filter did not observe a
hardware Event Handler Busy indication. It follows ring activity when a
speaker and a storage device swap ports. It leaves Apple's bulk handler
and the existing controller interrupt and polling settings in place.

Generate a separate candidate config on the supported Tahoe build.

```bash
python3 scripts/build-xhci-audio-test.py --ready-only EFI/OC/config.plist /tmp/config-ring2-ready.plist
```

The candidate was checked in an x86 emulator for both cycle states,
multiple dequeue positions and the hardware acknowledgement case. The
committed EFI still contains the hardware-verified fix from §15.
Hardware testing of the candidate should cover audio alone, storage alone,
and both in use on the same controller. Compare audio underruns, storage
throughput, resets, and file checksums before promoting the candidate.
