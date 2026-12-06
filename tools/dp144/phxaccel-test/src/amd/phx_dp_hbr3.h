#ifndef PHX_DP_HBR3_H
#define PHX_DP_HBR3_H

#include <stddef.h>
#include <stdint.h>

namespace phxdp {

struct LaneDrive {
    uint8_t swing;
    uint8_t emphasis;
};

enum class Pattern { Idle, Tps1, Tps3, Tps4 };
enum class Result { Success, AuxError, UnsupportedSink, PhyError, RecoveryFailed, EqualizationFailed };

struct LinkIo {
    void *context;
    bool (*read)(void *, uint32_t, uint8_t *, size_t);
    bool (*write)(void *, uint32_t, const uint8_t *, size_t);
    bool (*setPattern)(void *, Pattern);
    bool (*setLaneDrive)(void *, const LaneDrive (&)[4]);
    void (*waitUs)(void *, unsigned);
};

inline bool writeByte(const LinkIo &io, uint32_t reg, uint8_t value) {
    return io.write(io.context, reg, &value, 1);
}

inline uint8_t laneNibble(const uint8_t *pair, unsigned lane) {
    return (pair[lane / 2] >> ((lane % 2) * 4)) & 0x0f;
}

inline bool allLanesHave(const uint8_t *status, uint8_t flags) {
    for (unsigned lane = 0; lane < 4; ++lane) {
        if ((laneNibble(status, lane) & flags) != flags) return false;
    }
    return true;
}

inline void adjustDrive(const uint8_t *status, LaneDrive (&drive)[4]) {
    uint8_t swing = 0;
    uint8_t emphasis = 0;
    for (unsigned lane = 0; lane < 4; ++lane) {
        const uint8_t request = laneNibble(status + 4, lane);
        if ((request & 3) > swing) swing = request & 3;
        if ((request >> 2) > emphasis) emphasis = request >> 2;
    }
    // The DMCUB command applies a common setting to all four lanes on this PHY.
    if (swing + emphasis > 3) emphasis = 3 - swing;
    for (auto &lane : drive) lane = {swing, emphasis};
}

inline uint8_t sinkDrive(const LaneDrive &drive) {
    return static_cast<uint8_t>(drive.swing | (drive.emphasis << 3) |
                                (drive.swing == 3 ? 0x04 : 0) |
                                (drive.emphasis == 3 ? 0x20 : 0));
}

inline Result runPattern(const LinkIo &io, Pattern pattern, unsigned delayUs, LaneDrive (&drive)[4]) {
    const bool equalizing = pattern != Pattern::Tps1;
    if (!io.setPattern(io.context, pattern)) return Result::PhyError;

    for (unsigned attempt = 0; attempt < (equalizing ? 6u : 10u); ++attempt) {
        if (!io.setLaneDrive(io.context, drive)) return Result::PhyError;
        const uint8_t request[] = {
            static_cast<uint8_t>(pattern == Pattern::Tps4 ? 0x07 : equalizing ? 0x23 : 0x21),
            sinkDrive(drive[0]), sinkDrive(drive[1]), sinkDrive(drive[2]), sinkDrive(drive[3])
        };
        if (!io.write(io.context, 0x102, request, sizeof(request))) return Result::AuxError;
        io.waitUs(io.context, delayUs);

        uint8_t status[6];
        if (!io.read(io.context, 0x202, status, sizeof(status))) return Result::AuxError;
        if (!equalizing && allLanesHave(status, 1)) return Result::Success;
        if (equalizing && !allLanesHave(status, 1)) return Result::RecoveryFailed;
        if (equalizing && allLanesHave(status, 7) && (status[2] & 1)) return Result::Success;
        adjustDrive(status, drive);
    }
    return equalizing ? Result::EqualizationFailed : Result::RecoveryFailed;
}

// The caller blanks the stream and sets up the transmitter for four HBR3 lanes.
// This only trains the link. Clock routing, compression and rollback of the
// previous link belong to the modeset that calls it.
inline Result trainLink(const LinkIo &io, uint8_t rate) {
    if (rate != 0x14 && rate != 0x1e) return Result::UnsupportedSink;
    uint8_t caps[16];
    if (!io.read(io.context, 0x000, caps, sizeof(caps))) return Result::AuxError;
    if ((caps[14] & 0x80) && !io.read(io.context, 0x2200, caps, sizeof(caps))) return Result::AuxError;
    if (caps[1] < rate || (caps[2] & 0x9f) != 0x84 ||
        (rate == 0x1e ? !(caps[3] & 0x80) : !(caps[2] & 0x40))) {
        return Result::UnsupportedSink;
    }
    const unsigned interval = caps[14] & 0x7f;
    if (interval > 4) return Result::UnsupportedSink;

    Result result = Result::AuxError;
    LaneDrive drive[4] = {};
    if (writeByte(io, 0x108, 1) && writeByte(io, 0x101, 0x84) && writeByte(io, 0x100, rate)) {
        const unsigned delayUs = interval ? interval * 4000 : 400;
        result = runPattern(io, Pattern::Tps1, delayUs, drive);
        if (result == Result::Success) result = runPattern(io, rate == 0x1e ? Pattern::Tps4 : Pattern::Tps3, delayUs, drive);
    }

    const bool sinkIdle = writeByte(io, 0x102, 0);
    const bool sourceIdle = io.setPattern(io.context, Pattern::Idle);
    if (result != Result::Success) return result;
    if (!sinkIdle) return Result::AuxError;
    return sourceIdle ? Result::Success : Result::PhyError;
}

inline Result trainHbr3(const LinkIo &io) { return trainLink(io, 0x1e); }

} // namespace phxdp

#endif
