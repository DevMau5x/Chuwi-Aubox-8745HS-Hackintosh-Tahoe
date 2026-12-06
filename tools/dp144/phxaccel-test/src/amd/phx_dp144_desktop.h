#pragma once

#include "phx_dp144_pattern.h"

namespace phxdp::desktop144 {

using pattern144::Field;
using namespace scanout;

constexpr uint32_t kWidthPerPipe = 1920;
constexpr uint32_t kHeight = 2160;
constexpr uint32_t kSurfaceSize = (kHeight << 16) | kWidthPerPipe;
constexpr uint32_t kSurfaceConfig = 0x3aa5;
constexpr uint32_t kSurfaceControl = 0x3ada;
constexpr uint32_t kHubpControl = 0x3ab3;
constexpr uint32_t kHubpClock = 0x3ab4;
constexpr uint32_t kCompBuffer = 0x397a;
constexpr uint32_t kDet0 = 0x397b;
constexpr uint32_t kDet3 = 0x397e;
constexpr uint32_t kRightPowerStatus = 0x3547;
constexpr uint32_t kDpg0 = 0x4d14;
constexpr uint32_t kDpg3 = 0x4e22;
constexpr uint32_t kBlank = 1;
constexpr uint32_t kHubpSettings = 0x15f1;
constexpr uint32_t kFlipSettings = 0xf3;
constexpr uint32_t kUnderflow = 0x70000000;
constexpr uint32_t kDppClockCounter = 0x16efc;
constexpr uint32_t kSetDppClock = 6;
constexpr uint32_t kTtuDisable = 0x1000;
constexpr uint32_t kClearHubpErrors = 0x84000000;
constexpr uint32_t kLinearRequestsPerLine = kWidthPerPipe * 4 / 256;
constexpr uint32_t kDeliveryCycles = 0x45;
constexpr uint32_t kPrefetchDeliveryCycles = 0x22;

constexpr uint32_t cyclesPerRequest(uint32_t cyclesPerLine) {
    return (cyclesPerLine << 10) / kLinearRequestsPerLine;
}

// Prepare both DET allocations with both pipes blanked. A size unit is 64 KiB.
inline constexpr Field kClocksAndBuffers[] = {
    {kDet0, 7, 6}, {kDet3, 7, 6},
    {kHubpClock + kPipe3, 1, 1},
    {0x45c6, 0x10, 0x10},                        // DPP3 clock
    {0x15c, 0x00ff00ff, 0x00ff00ff},             // DPP3 DTO at the full reference rate
    {0x176, 0x1000, 0x1000},
};

// Use the capture's per-segment timing. Disable DCC metadata reads and use a
// one-line swath for the GOP's physical, linear, 32-bit RGB surface.
inline constexpr Field kFetchFields[] = {
    {0x3ab6, 0x100, 0x100},                      // Requestor deadline double buffering
    {0x3ab7, 0x04000000, 0x04000000},
    {0x3b2c, 0x00ff1ff0, 0x00e40000},             // ARGB component routing, single-plane DET
    {0x3ab1, 0x077f1f77, 0x03301b40},            // Luma request sizes, linear PTE row height
    {0x3ab2, 0x077f1f77, 0},
    {0x3ae9, 0xff, 0x56},                        // Requestor expansion modes
    {0x3b04, 0x7fff1fff, 0x00360004},            // H/V blank end, H adjusted on pipe 3
    {0x3b05, 0x0003ffff, 0x0000229c},             // First destination line of next frame
    {0x3b06, 0x001fffff, 0x4b01},                // Reference cycles per total line
    {0x3b07, 0x00071fff, 0x00010020},
    {0x3b1d, 0x001fffff, 0x24ed},                // Reference clock / pixel clock
    {0x3b08, 0xff3fffff, 0x590c4ec4},            // Prefetch distance and luma ratio
    {0x3b0a, 0x00003f7f, 0x1012},
    {0x3b0b, 0x007fffff, 0x4b},
    {0x3b0c, 0x007fffff, 0}, {0x3b0d, 0x007fffff, 0},
    {0x3b16, 0x0001ffff, 0}, {0x3b17, 0x007fffff, 0},
    {0x3b1a, 0x1fff1fff, kPrefetchDeliveryCycles}, {0x3b1b, 0x1fff1fff, kDeliveryCycles},
    {0x3aea, 0x3fff3fff, 0x012c0000},             // TTU QoS watermarks
    {0x3aeb, 0xf0ffffff, 0xe0000ad1},
    {0x3aec, 0x1fffffff, 0x08000000 | cyclesPerRequest(kDeliveryCycles)},
    {0x3aed, 0x007fffff, cyclesPerRequest(kPrefetchDeliveryCycles)},
};

// One bypassed RGB input per OPP. Keep the primary pipe's colour programming.
inline constexpr Field kCompositor[] = {
    {0x41d1, 0x3fff3fff, 0}, {0x41d2, 0x3fff3fff, kSurfaceSize},
    {0x41d3, 0x3fff3fff, kSurfaceSize},
    {0x45d0, 0x7f, 8},                          // DPP3 format follows GOP ARGB8888
    {0x45d1, 0x3f033111, 0x24000101},
    {0x45fc, 7, 0},                              // Bypass scaler
    {0x4612, 0x3fff3fff, 0},
    {0x4613, 0x3fff3fff, kSurfaceSize}, {0x4614, 0x3fff3fff, kSurfaceSize},
    {0x4615, 0xffffffff, 0}, {0x4616, 0x00003f00, 0x00003f00},
    {0x4621, 0x00000100, 0x00000100}, {0x4622, 0x00000007, 0},
    {0x9060, 0xf, 3}, {0x9061, 0xf, 0xf}, {0x9062, 0xf, 3},
    {0x9063, 0xff00c3f3, 0xff000022},
    {0x958c, 0x007fff0f, 0x4003},
};

inline constexpr Field kSurfaceFields[] = {
    {kSurfaceConfig, 0xf7f, 0}, {0x3aa6, 0xffffffff, 0}, {kTiling, 0x1f, 0},
    {kViewportStart, 0x3fff3fff, 0}, {kViewportSize, 0x3fff3fff, kSurfaceSize},
    {kPitch, 0x3fff, 0}, {0x3ac9, 0xf, 0},
    {kSurfaceControl, 0x000f7f7f, 0},
    {kFlipControl, kFlipSettings, 0},
};

template <unsigned N> struct SavedFields { uint32_t value[N]{}; };
struct State {
    SavedFields<sizeof(kClocksAndBuffers) / sizeof(Field)> clocks;
    SavedFields<sizeof(kCompositor) / sizeof(Field)> compositor;
    SavedFields<sizeof(kFetchFields) / sizeof(Field)> fetch[2];
    SavedFields<sizeof(kSurfaceFields) / sizeof(Field)> surface[2];
    uint32_t hubp[2]{};
    uint32_t dpg[2]{};
    uint64_t originalRightAddress = 0;
    uint64_t desktop = 0;
    uint32_t pitch = 0;
    uint32_t dppClock = 0;
    bool dppClockChanged = false;
    bool touched = false;
    bool clocksTouched = false;
    bool planesTouched = false;
};

inline bool writableRegister(uint32_t reg) {
    if (pattern144::contains(kClocksAndBuffers, reg) || pattern144::contains(kCompositor, reg) ||
        reg == kAddrLow + kPipe3 || reg == kAddrHigh + kPipe3 || reg == kDpg0 || reg == kDpg3)
        return true;
    for (auto pipe : kPipes) {
        if (reg == kHubpControl + pipe || pattern144::contains(kFetchFields, reg - pipe) ||
            pattern144::contains(kSurfaceFields, reg - pipe)) return true;
    }
    return false;
}

template <unsigned N>
inline void savePipe(const ScanoutIo &io, const Field (&fields)[N], SavedFields<N> &saved, uint32_t pipe) {
    for (unsigned i = 0; i < N; ++i) saved.value[i] = read(io, fields[i].address + pipe) & fields[i].mask;
}

template <unsigned N>
inline void restorePipe(const ScanoutIo &io, const Field (&fields)[N], const SavedFields<N> &saved, uint32_t pipe) {
    for (unsigned i = N; i > 0; --i) {
        const auto &field = fields[i - 1];
        compression::update(io, field.address + pipe, field.mask, saved.value[i - 1]);
    }
}

inline bool snapshot(const ScanoutIo &io, State &state) {
    state.desktop = address(io, kPipe0);
    state.dppClock = read(io, kDppClockCounter);
    state.pitch = read(io, kPitch) & 0x3fff;
    if (state.dppClock < 5330 || state.dppClock > 12000 || state.desktop != 0x8000000000ull || state.pitch != 3839 || (read(io, kFlipControl) & 0x100) ||
        (read(io, kSurfaceConfig) & 0xf7f) != 8 || (read(io, kTiling) & 0x1f) ||
        (read(io, kSurfaceControl) & 0x000f7f7f) || (read(io, 0x3ac9) & 0xf) ||
        (read(io, kViewportSize) & 0x3fff3fff) != ((2160u << 16) | 3840) ||
        (read(io, kViewportStart) & 0x3fff3fff) || (read(io, kHubpControl) & kBlank) ||
        !(read(io, kHubpControl + kPipe3) & kBlank) || (read(io, kHubpClock + kPipe3) & 1) ||
        (read(io, kRightPowerStatus) & 0xc0000000) || (read(io, kCompBuffer) & 0x80000000) ||
        (read(io, kDet0 + 1) & 0x707) || (read(io, kDet0 + 2) & 0x707) ||
        (read(io, kDet3) & 7) || (read(io, 0x958c) & 0xf) != 0xf)
        return false;
    pattern144::save(io, kClocksAndBuffers, state.clocks.value);
    pattern144::save(io, kCompositor, state.compositor.value);
    state.originalRightAddress = address(io, kPipe3);
    for (unsigned i = 0; i < 2; ++i) {
        savePipe(io, kFetchFields, state.fetch[i], kPipes[i]);
        savePipe(io, kSurfaceFields, state.surface[i], kPipes[i]);
        state.hubp[i] = read(io, kHubpControl + kPipes[i]) & kHubpSettings;
    }
    return true;
}

inline void setRightAddress(const ScanoutIo &io, uint64_t surface) {
    write(io, kAddrHigh + kPipe3, static_cast<uint32_t>(surface >> 32));
    write(io, kAddrLow + kPipe3, static_cast<uint32_t>(surface));
}

inline bool start(const ScanoutIo &io, State &state, void (*report)(const char *, uint32_t)) {
    if (state.desktop != address(io, kPipe0) || (read(io, kFlipControl) & 0x100)) {
        report("Primary framebuffer changed before split scanout", read(io, kAddrLow));
        return false;
    }
    if (read(io, kDppClockCounter) < pattern144::kClockMinMhz * 10) {
        state.dppClockChanged = true;
        if (!pattern144::requestClock(io, kSetDppClock, pattern144::kClockTargetMhz)) {
            report("DPPCLK request failed", read(io, pattern144::kSmuResponse));
            return false;
        }
        for (unsigned attempt = 0; attempt < 250 &&
             read(io, kDppClockCounter) < pattern144::kClockMinMhz * 10; ++attempt)
            io.delayUs(io.context, 5000);
        if (read(io, kDppClockCounter) < pattern144::kClockMinMhz * 10) {
            report("DPPCLK below the two-pipe requirement", read(io, kDppClockCounter));
            return false;
        }
    }
    report("DPPCLK in tenths of a MHz", read(io, kDppClockCounter));
    state.dpg[0] = read(io, kDpg0) & 0x71;
    state.dpg[1] = read(io, kDpg3) & 0x71;
    state.touched = true;
    for (auto pipe : kPipes)
        compression::update(io, kHubpControl + pipe, kHubpSettings, kBlank);
    if (!pattern144::wait(io, kHubpControl, 2, 2)) {
        report("HUBP0 did not drain before DET resize", read(io, kHubpControl));
        return false;
    }

    state.clocksTouched = true;
    pattern144::program(io, kClocksAndBuffers);
    const bool clockReady = pattern144::wait(io, kHubpClock + kPipe3, 0x500001, 0x500001);
    const bool det0Ready = pattern144::wait(io, kDet0, 0x707, 0x606);
    if (!clockReady || !det0Ready || (read(io, kCompBuffer) & 0x80000000)) {
        report("HUBP3 clock", read(io, kHubpClock + kPipe3));
        report("HUBP0 DET", read(io, kDet0));
        report("HUBP3 DET", read(io, kDet3));
        report("HUBBUB compressed buffer", read(io, kCompBuffer));
        return false;
    }
    state.planesTouched = true;
    for (auto pipe : kPipes) {
        for (const auto &field : kFetchFields) {
            const uint32_t value = field.address == 0x3b04 && pipe == kPipe3 ? 0x00360026 : field.value;
            compression::update(io, field.address + pipe, field.mask, value);
        }
        for (unsigned j = 0; j < sizeof(kSurfaceFields) / sizeof(Field); ++j) {
            const auto &field = kSurfaceFields[j];
            uint32_t value = field.value;
            if (field.address == kSurfaceConfig || field.address == 0x3aa6 || field.address == kTiling)
                value = state.surface[0].value[j];
            if (field.address == kPitch) value = state.pitch;
            if (field.address == kViewportStart && pipe == kPipe3) value = kWidthPerPipe;
            compression::update(io, field.address + pipe, field.mask, value);
        }
    }
    setRightAddress(io, state.desktop);
    pattern144::program(io, kCompositor);
    for (auto pipe : kPipes) {
        // Preserve the GOP's physical linear scanout request policy while testing both pipes.
        compression::update(io, kHubpControl + pipe, kHubpSettings | kClearHubpErrors,
                            kTtuDisable | kClearHubpErrors);
        compression::update(io, kHubpControl + pipe, kClearHubpErrors, 0);
    }
    // The previously idle pipe does not allocate its requested DET segments
    // until it starts fetching. Keep the pattern selected until allocation latches.
    if (!pattern144::wait(io, kDet3, 0x707, 0x606)) {
        report("HUBP3 DET did not apply after unblank", read(io, kDet3));
        report("HUBP3 status", read(io, kHubpControl + kPipe3));
        return false;
    }
    io.delayUs(io.context, 20000);
    if (!splitActive(io, state.pitch + 1)) {
        for (auto pipe : kPipes) {
            report("HUBP viewport start", read(io, kViewportStart + pipe));
            report("HUBP viewport size", read(io, kViewportSize + pipe));
            report("HUBP pitch", read(io, kPitch + pipe));
            report("HUBP address high", read(io, kAddrHigh + pipe));
            report("HUBP address low", read(io, kAddrLow + pipe));
        }
        return false;
    }
    return true;
}

inline bool healthy(const ScanoutIo &io, const State &state) {
    return splitActive(io, state.pitch + 1) &&
           !(read(io, kDpg0) & 1) && !(read(io, kDpg3) & 1) &&
           !((read(io, kHubpControl) | read(io, kHubpControl + kPipe3)) & (kUnderflow | kBlank));
}

inline bool restoreDppClock(const ScanoutIo &io, const State &state) {
    if (!state.dppClockChanged) return true;
    if (!pattern144::requestClock(io, kSetDppClock, (state.dppClock + 9) / 10)) return false;
    for (unsigned attempt = 0; attempt < 250; ++attempt) {
        const uint32_t current = read(io, kDppClockCounter);
        if (current + 60 >= state.dppClock && current <= state.dppClock + 60) return true;
        io.delayUs(io.context, 5000);
    }
    return false;
}

inline bool stop(const ScanoutIo &io, State &state, void (*report)(const char *, uint32_t)) {
    if (!state.touched) return true;
    if (state.clocksTouched) {
        // Release DET while both pipes can still observe a display update.
        for (unsigned i = 0; i < 2; ++i) {
            const auto &field = kClocksAndBuffers[i];
            compression::update(io, field.address, field.mask, state.clocks.value[i]);
        }
    }
    compression::update(io, kDpg0, 0x71, state.dpg[0]);
    compression::update(io, kDpg3, 0x71, state.dpg[1]);
    for (auto pipe : kPipes) compression::update(io, kHubpControl + pipe, kBlank, kBlank);
    const bool leftIdle = pattern144::wait(io, kHubpControl, 2, 2);
    const bool rightIdle = !(read(io, kHubpClock + kPipe3) & 1) ||
                           pattern144::wait(io, kHubpControl + kPipe3, 2, 2);
    if (state.planesTouched) {
        restorePipe(io, kCompositor, state.compositor, 0);
        setRightAddress(io, state.originalRightAddress);
        for (unsigned i = 0; i < 2; ++i) {
            restorePipe(io, kSurfaceFields, state.surface[i], kPipes[i]);
            restorePipe(io, kFetchFields, state.fetch[i], kPipes[i]);
        }
    }
    bool detRestored = true;
    if (state.clocksTouched) {
        const bool rightDet = pattern144::wait(io, kDet3, 0x707, state.clocks.value[1] * 0x101);
        const bool leftDet = pattern144::wait(io, kDet0, 0x707, state.clocks.value[0] * 0x101);
        detRestored = rightDet && leftDet;
        if (!leftDet) report("HUBP0 DET rollback", read(io, kDet0));
        if (!rightDet) report("HUBP3 DET rollback", read(io, kDet3));
        pattern144::restore(io, kClocksAndBuffers, state.clocks.value);
    }
    if (!leftIdle) report("HUBP0 did not drain during rollback", read(io, kHubpControl));
    if (!rightIdle) report("HUBP3 did not drain during rollback", read(io, kHubpControl + kPipe3));
    for (unsigned i = 0; i < 2; ++i)
        compression::update(io, kHubpControl + kPipes[i], kHubpSettings, state.hubp[i]);
    state.touched = false;
    return detRestored && leftIdle && rightIdle && address(io, kPipe0) == state.desktop &&
           (read(io, kViewportSize) & 0x3fff3fff) == ((2160u << 16) | 3840) &&
           (read(io, kDet0) & 7) == state.clocks.value[0] &&
           (read(io, kDet3) & 7) == state.clocks.value[1];
}

} // namespace phxdp::desktop144
