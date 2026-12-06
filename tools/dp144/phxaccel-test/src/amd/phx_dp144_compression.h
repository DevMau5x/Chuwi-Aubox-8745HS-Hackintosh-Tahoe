#pragma once

#include "phx_dp144_dsc_profile.h"
#include "phx_dp144_odm.h"
#include "phx_dp144_scanout.h"

namespace phxdp::compression {

constexpr uint32_t kVideoStream = 0x56cc;
constexpr uint32_t kVideoEnabledOrActive = 0x10001;
constexpr uint32_t kVpgIndex = 0x5628;
constexpr uint32_t kVpgData = 0x5629;
constexpr uint32_t kVpgCommit = 0x562b;
constexpr uint32_t kVpgStatus = 0x562c;
constexpr uint32_t kVpgConflictClear = 1u << 4;
constexpr uint32_t kVpgLock = 1;
constexpr uint32_t kVpgConflictOrLock = 3;
constexpr uint32_t kDscStreamControl = 0x5712;
constexpr uint32_t kDscEngineBases[] = {scanout::kDsc0, scanout::kDsc3};

inline void update(const ScanoutIo &io, uint32_t reg, uint32_t mask, uint32_t value) {
    scanout::write(io, reg, (scanout::read(io, reg) & ~mask) | (value & mask));
}

// Requires a blank DIG1 stream, powered DSC blocks, and an initialized VPG.
// The modeset owns clocks, FEC, rollback, and restarting the video stream.
inline bool writePps(const ScanoutIo &io, const uint32_t (&packets)[4][9]) {
    using scanout::read;
    using scanout::write;
    if ((read(io, kVideoStream) & kVideoEnabledOrActive) ||
        (read(io, kVpgStatus) & kVpgLock)) return false;

    write(io, kVpgStatus, kVpgConflictClear);
    for (unsigned part = 0; part < 4; ++part) {
        const unsigned slot = 11 + part;
        for (unsigned word = 0; word < 9; ++word) {
            // The debug MMIO write reads the data port back, advancing the index again.
            write(io, kVpgIndex, slot * 9 + word);
            write(io, kVpgData, packets[part][word]);
        }
        write(io, kVpgCommit, 1u << slot);
        const uint32_t pending = 1u << (16 + slot);
        unsigned attempt = 0;
        for (; attempt < 100; ++attempt) {
            if (!(read(io, kVpgCommit) & pending)) break;
            io.delayUs(io.context, 10);
        }
        if (attempt == 100 || (read(io, kVpgStatus) & kVpgConflictOrLock)) return false;
    }
    return true;
}

inline bool encodePps(const ScanoutIo &io) {
    uint32_t packets[4][9];
    for (unsigned part = 0; part < 4; ++part) {
        packets[part][0] = kDscPpsVpgHeader;
        for (unsigned word = 0; word < 8; ++word)
            packets[part][word + 1] = kAuBox4k144StreamPps[part][word];
    }
    return writePps(io, packets);
}

inline bool programEncoders(const ScanoutIo &io) {
    using scanout::read;
    using scanout::write;
    if (read(io, kVideoStream) & kVideoEnabledOrActive) return false;

    for (const uint32_t base : kDscEngineBases) {
        // The two encoders have the same register layout. Each receives one half of the source.
        write(io, base + 5, 0x000a0000); // RGB input, 10 bits per component
        write(io, base + 6, 0x08700780); // 1920 × 2160 input
        write(io, base + 10, 0x0013011f);
        write(io, base + 11, 0x00003ac0);
        for (unsigned word = 0; word < 23; ++word) write(io, base + 14 + word, kAuBox4k144DscPps[word]);
        update(io, base, 1, 1);
        if (!(read(io, base) & 1) || read(io, base + 16) != kAuBox4k144DscPps[2]) return false;
    }
    update(io, 0x4f24, 0x71, 0x01); // DSC0 receives OPP0.
    update(io, 0x4f27, 0x71, 0x31); // DSC3 receives OPP3.
    const auto odm = auBox4k144Odm();
    update(io, 0x4f8e, 0x1fff1fff, odm.widthControl);
    write(io, 0x4f8d, odm.bytesPerPixel);
    update(io, scanout::kOdmFormat, 0x33, odm.formatControl);
    update(io, kDscStreamControl, 1, 1);
    return (read(io, kDscStreamControl) & 1) != 0;
}

} // namespace phxdp::compression
