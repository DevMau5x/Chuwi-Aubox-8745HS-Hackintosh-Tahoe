#pragma once

#include "phx_dp144_compression.h"
#include "phx_primary_link_trial.h"

namespace phxdp::pattern144 {

constexpr uint32_t kDispClockCounter = 0x16efb;
constexpr uint32_t kSmuMessage = 0x16283;
constexpr uint32_t kSmuArgument = 0x16293;
constexpr uint32_t kSmuResponse = 0x1629b;
constexpr uint32_t kDentistClock = 0x124;
constexpr uint32_t kOtgPhase = 0x141;
constexpr uint32_t kOtgModulo = 0x142;
constexpr uint32_t kOtgControl = 0x5001;
constexpr uint32_t kOtgClock = 0x5045;
constexpr uint32_t kVtgControl = 0x39ed;
constexpr uint32_t kOtgBusy = 0x10000;
constexpr uint32_t kVtgEnable = 0x80000000;
constexpr uint32_t kFecReady = 0x20;
constexpr uint32_t kFecEnable = 0x10;
constexpr uint32_t kFecActive = 0x40;
constexpr uint32_t kDscDomain0Status = 0x354a;
constexpr uint32_t kDscDomain3Status = 0x3550;
constexpr uint32_t kDscPowerState = 0xc0000000;
constexpr uint32_t kDscClockDto = 0x167;
constexpr uint32_t kAfmtClock = 0x5670;
constexpr uint32_t kPpsSlots = 0x78000000;
constexpr uint32_t kClockMinMhz = 666;
constexpr uint32_t kClockTargetMhz = 686;
constexpr uint32_t kPatternVtg = 0x08a60006;
constexpr uint32_t kPatternPixelClockKhz = 665535;
constexpr uint32_t kHbr3 = 0x1e;
constexpr uint32_t kHbr2 = 0x14;

struct Field {
    uint32_t address;
    uint32_t mask;
    uint32_t value;
};

// Timing, routing and packet fields from the successful Ubuntu 4K144 capture.
// The two DPGs supply solid blue and green halves without fetching any pixels from VRAM.
inline constexpr Field kModeFields[] = {
    {0x12f, 0x7, 2},                              // OTG0 K1/K2 divisors
    {kOtgPhase, 0xffffffff, kPatternPixelClockKhz * 1000},
    {0x4fea, 0x7fff, 4159},                        // H total
    {0x4feb, 0x7fff7fff, 0x00e00fe0},             // H blank
    {0x4fec, 0x7fff7fff, 0x00800000},             // H sync
    {0x4fed, 1, 0},                                // H polarity
    {0x4fef, 0x7fff, 2221},                        // V total
    {0x4ff0, 0x7fff, 2221},
    {0x4ff1, 0x7fff, 2221},
    {0x4ff3, 0x00020003, 0},                      // Fixed refresh
    {0x4ff6, 0x7fff7fff, 0x003608a6},             // V blank
    {0x4ff7, 0x7fff7fff, 0x000a0000},             // V sync
    {0x4ff8, 1, 1},                                // V polarity
    {0x5046, 0x7fff, 0x3d},                       // V startup
    {0x5047, 0x03ffffff, 0x01470410},             // V update
    {0x5048, 0x7fff, 0x1a3},                      // V ready
    {0x4fee, 3, 1},                                // Two-way horizontal division
    {0x4e5a, 1, 1},                                // OPP3 clock
    {0x4d16, 0xffffffff, 0x07800870},
    {0x4d1a, 0xffffffff, 0},
    {0x4d17, 0xffffffff, 0},
    {0x4d18, 0xffffffff, 0},
    {0x4d19, 0xffffffff, 0xc000c000},
    {0x4d14, 0x71, 0x41},
    {0x4e24, 0xffffffff, 0x07800870},
    {0x4e28, 0xffffffff, 1920},
    {0x4e25, 0xffffffff, 0},
    {0x4e26, 0xffffffff, 0xc000c000},
    {0x4e27, 0xffffffff, 0},
    {0x4e22, 0x71, 0x41},
    {0x4f90, 0xff, auBox4k144Odm().memorySelection},
    {scanout::kOdmSources, 0xffff0303, auBox4k144Odm().dataSources},
    {0x4f8e, 0x1fff1fff, auBox4k144Odm().widthControl},
    {0x56c9, 0x47000007, 0x42000000},             // 10 bpc RGB, two pixels/clock
    {0x56ca, 0xff000000, 0x40000000},             // MSA MISC0, RGB 10 bpc
    {0x56ce, 0xff, 0x40},
    {0x570c, 0xffffffff, 0x104008ae},             // MSA total
    {0x570d, 0xffffffff, 0x00e00036},             // MSA start
    {0x570e, 0xffffffff, 0x0080800a},             // MSA sync
    {0x570f, 0xffffffff, 0x0f000870},             // MSA active size
    {0x5651, 0x300, 0x100},                       // DIG FIFO input is two pixels/clock
};

inline constexpr Field kCompressionFields[] = {
    {0x4f24, 0x71, 1},                             // DSC0 forwarding
    {0x4f27, 0x71, 0x31},                          // DSC3 forwarding
    {0x4f8c, 0x33, auBox4k144Odm().formatControl},
    {0x4f8d, 0xffffffff, auBox4k144Odm().bytesPerPixel},
    {0x5712, 1, 1},                                // DP DSC mode
    {0x5713, 0x10000000, 0x10000000},             // GSP11 holds a 128-byte PPS
    {0x571a, 0xffff8000, 0x00030000},             // VBID6 changes after PPS is sent
    {0x5721, 0xffff0030, 0x00020010},             // Send GSP11 at line 2
    {0x56eb, 1, 1},                                // Enable secondary packets
};
inline constexpr unsigned kEncoderOffsets[] = {0, 5, 6, 10, 11};

template <unsigned N> inline bool contains(const Field (&fields)[N], uint32_t reg) {
    for (const auto &field : fields)
        if (field.address == reg) return true;
    return false;
}

inline bool writableRegister(uint32_t reg) {
    if (contains(kModeFields, reg) || contains(kCompressionFields, reg)) return true;
    for (const auto base : compression::kDscEngineBases) {
        if (reg >= base + 14 && reg < base + 37) return true;
        for (const auto offset : kEncoderOffsets)
            if (reg == base + offset) return true;
    }
    switch (reg) {
    case kOtgControl: case kVtgControl: case kDentistClock: case kAfmtClock:
    case kSmuMessage: case kSmuArgument: case kSmuResponse:
    case compression::kVpgIndex: case compression::kVpgData:
    case compression::kVpgCommit: case compression::kVpgStatus:
        return true;
    default:
        return false;
    }
}

template <unsigned N> inline void save(const ScanoutIo &io, const Field (&fields)[N], uint32_t (&saved)[N]) {
    for (unsigned i = 0; i < N; ++i) saved[i] = scanout::read(io, fields[i].address) & fields[i].mask;
}

template <unsigned N> inline void program(const ScanoutIo &io, const Field (&fields)[N]) {
    for (const auto &field : fields) compression::update(io, field.address, field.mask, field.value);
}

template <unsigned N> inline void restore(const ScanoutIo &io, const Field (&fields)[N], const uint32_t (&saved)[N]) {
    for (unsigned i = N; i > 0; --i) {
        const auto &field = fields[i - 1];
        compression::update(io, field.address, field.mask, saved[i - 1]);
    }
}

struct State {
    uint32_t mode[sizeof(kModeFields) / sizeof(*kModeFields)]{};
    uint32_t compression[sizeof(kCompressionFields) / sizeof(*kCompressionFields)]{};
    uint32_t encoder[2][28]{};
    uint32_t pps[4][9]{};
    uint32_t vpgIndex = 0;
    uint32_t afmtClock = 0;
    uint32_t vtg = 0;
    uint32_t dispClock = 0;
    uint8_t fec = 0;
    uint8_t dsc = 0;
    bool clockChanged = false;
    bool streamTouched = false;
    bool linkChanged = false;
    bool timingChanged = false;
    bool modeChanged = false;
    bool compressionChanged = false;
    bool ppsChanged = false;
};

inline bool wait(const ScanoutIo &io, uint32_t address, uint32_t mask, uint32_t value) {
    for (unsigned attempt = 0; attempt < 150; ++attempt) {
        if ((scanout::read(io, address) & mask) == value) return true;
        io.delayUs(io.context, 2000);
    }
    return false;
}

inline bool timingOff(const ScanoutIo &io) {
    compression::update(io, kOtgControl, 1, 0);
    compression::update(io, kVtgControl, kVtgEnable, 0);
    return wait(io, kOtgClock, kOtgBusy, 0);
}

inline bool timingOn(const ScanoutIo &io, uint32_t vtg) {
    scanout::write(io, kVtgControl, vtg);
    compression::update(io, kOtgControl, 1, 1);
    return wait(io, kOtgClock, kOtgBusy, kOtgBusy);
}

inline bool clockNear(const ScanoutIo &io, uint32_t target) {
    for (unsigned attempt = 0; attempt < 250; ++attempt) {
        const uint32_t clock = scanout::read(io, kDispClockCounter);
        if (clock + 60 >= target && clock <= target + 60) return true;
        io.delayUs(io.context, 5000);
    }
    return false;
}

inline bool awaitClockMailbox(const ScanoutIo &io) {
    for (unsigned attempt = 0; attempt < 500; ++attempt) {
        const uint32_t response = scanout::read(io, kSmuResponse);
        if (response == 0xff) scanout::write(io, kSmuResponse, 1);
        if (response) return response == 1;
        io.delayUs(io.context, 5000);
    }
    return false;
}

inline bool requestClock(const ScanoutIo &io, uint32_t message, uint32_t mhz) {
    if (!awaitClockMailbox(io)) return false;
    scanout::write(io, kSmuResponse, 0);
    scanout::write(io, kSmuArgument, mhz);
    scanout::write(io, kSmuMessage, message);
    return awaitClockMailbox(io);
}

inline bool requestDispClock(const ScanoutIo &io, uint32_t mhz) { return requestClock(io, 4, mhz); }

inline void resyncDio(const ScanoutIo &io) {
    const uint32_t divider = (scanout::read(io, kDentistClock) >> 8) & 0x7f;
    compression::update(io, kDentistClock, 0x7f, divider);
}

inline bool snapshot(primary::Trial &trial, State &state) {
    const auto &io = trial.registers;
    state.dispClock = scanout::read(io, kDispClockCounter);
    state.vtg = scanout::read(io, kVtgControl);
    if (!(state.vtg & kVtgEnable) || !(scanout::read(io, kOtgControl) & 1) ||
        scanout::read(io, kOtgModulo) != 600000000 || state.dispClock < 5330 || state.dispClock > 12000 ||
        !(scanout::read(io, 0x4d4c) & 1) || (scanout::read(io, 0x4e5a) & 1) ||
        ((scanout::read(io, kDscDomain0Status) | scanout::read(io, kDscDomain3Status)) & kDscPowerState) ||
        (scanout::read(io, kDscClockDto) & 9) ||
        (scanout::read(io, 0x4f24) & 0x1101) || (scanout::read(io, 0x4f27) & 0x1101) ||
        (scanout::read(io, compression::kVpgStatus) & 3) ||
        (scanout::read(io, compression::kVpgCommit) & kPpsSlots) ||
        (scanout::read(io, 0x5721) & 0x10)) return false;
    uint8_t fecCapability = 0;
    if (!primary::receiverRead(&trial, 0x90, &fecCapability, 1) || !(fecCapability & 1) ||
        !primary::receiverRead(&trial, 0x120, &state.fec, 1) || state.fec ||
        !primary::receiverRead(&trial, 0x160, &state.dsc, 1) || state.dsc) return false;
    save(io, kModeFields, state.mode);
    save(io, kCompressionFields, state.compression);
    state.afmtClock = scanout::read(io, kAfmtClock) & 1;
    for (unsigned i = 0; i < 2; ++i) {
        const uint32_t base = compression::kDscEngineBases[i];
        for (unsigned j = 0; j < 5; ++j) state.encoder[i][j] = scanout::read(io, base + kEncoderOffsets[j]);
        for (unsigned j = 0; j < 23; ++j) state.encoder[i][5 + j] = scanout::read(io, base + 14 + j);
    }
    return true;
}

inline bool sinkWrite(primary::Trial &trial, uint32_t reg, uint8_t value) {
    return primary::receiverWrite(&trial, reg, &value, 1);
}

inline bool setPps(const ScanoutIo &io, State &state) {
    state.vpgIndex = scanout::read(io, compression::kVpgIndex) & 0xff;
    for (unsigned part = 0; part < 4; ++part) {
        for (unsigned word = 0; word < 9; ++word) {
            scanout::write(io, compression::kVpgIndex, (11 + part) * 9 + word);
            state.pps[part][word] = scanout::read(io, compression::kVpgData);
        }
    }
    state.ppsChanged = true;
    const bool success = compression::encodePps(io);
    scanout::write(io, compression::kVpgIndex, state.vpgIndex);
    return success;
}

inline bool fecActive(primary::Trial &trial) {
    uint8_t sinkStatus = 0;
    return (primary::read(trial, primary::kPhy) & 0x70) == 0x70 &&
           primary::receiverRead(&trial, 0x280, &sinkStatus, 1) && (sinkStatus & 1);
}

inline bool start(primary::Trial &trial, State &state) {
    const auto &io = trial.registers;
    // The SMU performs its divider transition while the current output is running.
    if (state.dispClock < kClockMinMhz * 10) {
        state.clockChanged = true;
        if (!requestDispClock(io, kClockTargetMhz)) {
            trial.report("DISPCLK request did not complete", scanout::read(io, kSmuResponse));
            return false;
        }
        trial.report("SMU reported DISPCLK in MHz", scanout::read(io, kSmuArgument));
        resyncDio(io);
        for (unsigned attempt = 0; attempt < 250 &&
             scanout::read(io, kDispClockCounter) < kClockMinMhz * 10; ++attempt) {
            primary::delay(trial, 5000);
        }
        if (scanout::read(io, kDispClockCounter) < kClockMinMhz * 10) {
            trial.report("DISPCLK below the 4K144 requirement", scanout::read(io, kDispClockCounter));
            return false;
        }
    }
    state.streamTouched = true;
    if (!primary::blankStream(trial)) return false;
    state.linkChanged = true;
    if (!sinkWrite(trial, 0x120, 1)) return false;
    trial.phy |= kFecReady;
    if (!primary::retrain(trial, kHbr3)) return false;
    primary::delay(trial, 8000);
    compression::update(io, primary::kPhy, kFecEnable, kFecEnable);
    if (!wait(io, primary::kPhy, kFecActive, kFecActive)) {
        trial.report("FEC did not activate", primary::read(trial, primary::kPhy));
        return false;
    }

    state.timingChanged = true;
    if (!timingOff(io)) {
        trial.report("OTG0 did not stop", scanout::read(io, kOtgClock));
        return false;
    }
    state.modeChanged = true;
    program(io, kModeFields);
    if (!wait(io, 0x4e5a, 2, 2)) {
        trial.report("OPP3 clock did not start", scanout::read(io, 0x4e5a));
        return false;
    }
    state.compressionChanged = true;
    compression::update(io, kAfmtClock, 1, 1);
    if (!compression::programEncoders(io) || !setPps(io, state)) {
        trial.report("DSC encoder or PPS programming failed", scanout::read(io, compression::kVpgStatus));
        return false;
    }
    program(io, kCompressionFields);
    if (!sinkWrite(trial, 0x160, 1) || !timingOn(io, kPatternVtg | kVtgEnable)) return false;
    resyncDio(io);
    primary::delay(trial, 20000);
    if (!wait(io, 0x4f24, 0x1100, 0x1000) || !wait(io, 0x4f27, 0x1100, 0x1000)) {
        trial.report("DSC forwarding did not latch", scanout::read(io, 0x4f27));
        return false;
    }
    // Match the captured DIG1 M/N programming: 0x692b with N=0x8000
    // and DP_VID_N_MUL=1 for the two-pixel-per-clock stream.
    primary::Trial compressed = trial;
    compressed.mnControl = 0x500;
    const uint32_t m = static_cast<uint32_t>(uint64_t(kPatternPixelClockKhz) * compressed.n / 810000);
    return primary::enableStreamWithM(compressed, m);
}

inline bool stop(primary::Trial &trial, State &state) {
    const auto &io = trial.registers;
    const bool blanked = !state.streamTouched || primary::blankStream(trial);
    bool packetsRestored = true;
    bool forwardingOff = true;
    if (state.compressionChanged) {
        // Disconnect DSC while the timing generator is still running so the updates latch.
        restore(io, kCompressionFields, state.compression);
        const bool firstOff = wait(io, 0x4f24, 0x1100, 0);
        const bool secondOff = wait(io, 0x4f27, 0x1100, 0);
        forwardingOff = firstOff && secondOff;
        if (state.ppsChanged) {
            packetsRestored = compression::writePps(io, state.pps);
            scanout::write(io, compression::kVpgIndex, state.vpgIndex);
        }
        compression::update(io, kAfmtClock, 1, state.afmtClock);
        for (unsigned i = 0; i < 2; ++i) {
            const uint32_t base = compression::kDscEngineBases[i];
            compression::update(io, base, 1, state.encoder[i][0]);
            for (unsigned j = 1; j < 5; ++j) scanout::write(io, base + kEncoderOffsets[j], state.encoder[i][j]);
            for (unsigned j = 0; j < 23; ++j) scanout::write(io, base + 14 + j, state.encoder[i][5 + j]);
        }
    }
    bool sinkRestored = true;
    if (state.linkChanged) {
        const bool sinkDscRestored = sinkWrite(trial, 0x160, state.dsc);
        trial.phy &= ~kFecReady;
        compression::update(io, primary::kPhy, 0x30, trial.phy);
        sinkRestored = sinkWrite(trial, 0x120, state.fec) && sinkDscRestored;
    }
    bool timingRestored = true;
    if (state.modeChanged) {
        const bool stopped = timingOff(io);
        restore(io, kModeFields, state.mode);
        timingRestored = timingOn(io, state.vtg) && stopped;
    } else if (state.timingChanged) {
        timingRestored = timingOn(io, state.vtg);
    }
    if (state.modeChanged) resyncDio(io);
    const bool linkRestored = state.linkChanged ? primary::switchRate(trial, kHbr2) :
                              !state.streamTouched || primary::enableStream(trial, kHbr2);
    if (!linkRestored) primary::restoreStream(trial);

    bool clockRestored = true;
    if (state.clockChanged) {
        clockRestored = requestDispClock(io, (state.dispClock + 9) / 10);
        resyncDio(io);
        clockRestored = clockNear(io, state.dispClock) && clockRestored;
        if (!clockRestored) trial.report("DISPCLK rollback did not reach its baseline", scanout::read(io, kDispClockCounter));
    }
    return blanked && packetsRestored && forwardingOff && sinkRestored &&
           timingRestored && clockRestored && linkRestored;
}

} // namespace phxdp::pattern144
