#pragma once

#include <stdint.h>

namespace phxdp {

struct ScanoutIo {
    void *context;
    uint32_t (*read)(void *, uint32_t);
    void (*write)(void *, uint32_t, uint32_t);
    void (*delayUs)(void *, unsigned);
};

namespace scanout {

constexpr uint32_t kPipe0 = 0;
constexpr uint32_t kPipe3 = 0x294;
constexpr uint32_t kPipes[] = {kPipe0, kPipe3};
constexpr uint32_t kViewportStart = 0x3aa9;
constexpr uint32_t kViewportSize = 0x3aaa;
constexpr uint32_t kTiling = 0x3aa7;
constexpr uint32_t kPitch = 0x3ac7;
constexpr uint32_t kAddrLow = 0x3aca;
constexpr uint32_t kAddrHigh = 0x3acb;
constexpr uint32_t kFlipControl = 0x3adb;
constexpr uint32_t kOdmSources = 0x4f8b;
constexpr uint32_t kOdmFormat = 0x4f8c;
constexpr uint32_t kUpdateLock = 0x504a;
constexpr uint32_t kLockSelect = 0x5051;
constexpr uint32_t kDsc0 = 0x64c0;
constexpr uint32_t kDsc3 = 0x65d4;
constexpr uint32_t kLastRegister = kDsc3;

inline uint32_t read(const ScanoutIo &io, uint32_t reg) { return io.read(io.context, reg); }
inline void write(const ScanoutIo &io, uint32_t reg, uint32_t value) { io.write(io.context, reg, value); }

inline uint64_t address(const ScanoutIo &io, uint32_t pipe) {
    return (uint64_t(read(io, kAddrHigh + pipe) & 0xffff) << 32) | read(io, kAddrLow + pipe);
}

inline bool splitActive(const ScanoutIo &io, uint32_t pitchPixels) {
    constexpr uint32_t viewportMask = 0x3fff3fff;
    constexpr uint32_t viewportSize = (2160u << 16) | 1920;
    if ((read(io, kOdmSources) & 0xffff0303) != 0x00300001 ||
        (read(io, kOdmFormat) & 0x33) != 0x10 ||
        !(read(io, kDsc0) & read(io, kDsc3) & 1)) return false;

    for (uint32_t pipe : kPipes) {
        const uint32_t x = pipe == kPipe0 ? 0 : 1920;
        const uint32_t pitch = read(io, kPitch + pipe) & 0x3fff;
        if ((read(io, kViewportStart + pipe) & viewportMask) != x ||
            (read(io, kViewportSize + pipe) & viewportMask) != viewportSize ||
            (read(io, kTiling + pipe) & 0x1f) ||
            (pitch != pitchPixels && pitch + 1 != pitchPixels)) return false;
    }
    return pitchPixels >= 3840 && address(io, kPipe0) == address(io, kPipe3);
}

inline bool splitFlipPending(const ScanoutIo &io) {
    return ((read(io, kFlipControl) | read(io, kFlipControl + kPipe3)) & 0x100) != 0;
}

inline bool pointSplit(const ScanoutIo &io, uint64_t address) {
    constexpr uint32_t lockBusy = 0x101;
    constexpr uint32_t lockStatus = 0x100;
    constexpr uint32_t lockSelectMask = 0x0e000000;
    if (address >> 48 || (read(io, kUpdateLock) & lockBusy) || splitFlipPending(io)) return false;
    const uint32_t oldSelect = read(io, kLockSelect);
    write(io, kLockSelect, oldSelect & ~lockSelectMask);
    write(io, kUpdateLock, 1);
    bool locked = false;
    for (unsigned attempt = 0; attempt < 20; ++attempt) {
        if (read(io, kUpdateLock) & lockStatus) { locked = true; break; }
        io.delayUs(io.context, 1);
    }
    if (locked) {
        for (uint32_t pipe : kPipes) {
            const uint32_t control = read(io, kFlipControl + pipe);
            if (control & 2) write(io, kFlipControl + pipe, control & ~2u);
            write(io, kAddrHigh + pipe, static_cast<uint32_t>(address >> 32));
            write(io, kAddrLow + pipe, static_cast<uint32_t>(address));
        }
    }
    write(io, kUpdateLock, 0);
    if (oldSelect & lockSelectMask) write(io, kLockSelect, oldSelect);
    return locked;
}

} // namespace scanout
} // namespace phxdp
