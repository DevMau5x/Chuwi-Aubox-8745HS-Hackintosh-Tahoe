#pragma once

#include "phx_dp144_aux.h"
#include "phx_dp_hbr3.h"

namespace phxdp::primary {

constexpr uint32_t kLink = 0x56c8;
constexpr uint32_t kStream = 0x56cc;
constexpr uint32_t kSteerFifo = 0x56cd;
constexpr uint32_t kDigFeControl = 0x564b;
constexpr uint32_t kDigFifo = 0x5651;
constexpr uint32_t kInternal = 0x56cf;
constexpr uint32_t kMnControl = 0x56d0;
constexpr uint32_t kN = 0x56d1;
constexpr uint32_t kM = 0x56d2;
constexpr uint32_t kFraming = 0x56d3;
constexpr uint32_t kPhy = 0x56d7;
constexpr uint32_t kPattern = 0x56d8;
constexpr uint32_t kPrbs = 0x56dd;
constexpr uint32_t kScrambler = 0x56de;
constexpr uint32_t kFrameCount = 0x500c;
constexpr uint32_t kTrained = 0x10;
constexpr uint32_t kStreamActive = 0x10000;
constexpr uint32_t kKeepout = 0x100000;
constexpr uint32_t kDigFeClockOn = 0x01000000;
constexpr uint32_t kDigFifoResetDone = 0x00100000;

enum class PhyAction : uint8_t { Off = 0, On = 1, LaneDrive = 11 };

struct Trial {
    ScanoutIo registers;
    bool (*phyCommand)(void *, PhyAction, uint8_t, uint8_t);
    void (*report)(const char *, uint32_t);
    uint32_t stream = 0, mnControl = 0, m = 0, n = 0;
    uint32_t framing = 0, phy = 0, internal = 0, prbs = 0, scrambler = 0;
    uint8_t rate = 0x14;
    uint8_t downspread = 0;
};

inline uint32_t read(const Trial &trial, uint32_t reg) { return scanout::read(trial.registers, reg); }
inline void write(const Trial &trial, uint32_t reg, uint32_t value) { scanout::write(trial.registers, reg, value); }
inline void delay(const Trial &trial, unsigned us) { trial.registers.delayUs(trial.registers.context, us); }

inline bool receiverRead(void *ctx, uint32_t address, uint8_t *bytes, size_t count) {
    const auto &trial = *static_cast<Trial *>(ctx);
    return aux1::native(trial.registers, address, nullptr, bytes, count);
}
inline bool receiverWrite(void *ctx, uint32_t address, const uint8_t *bytes, size_t count) {
    const auto &trial = *static_cast<Trial *>(ctx);
    return aux1::native(trial.registers, address, bytes, nullptr, count);
}
inline bool phyCommand(const Trial &trial, PhyAction action, uint8_t drive = 0) {
    return trial.phyCommand(trial.registers.context, action, trial.rate, drive);
}
inline bool sourcePattern(void *ctx, Pattern pattern) {
    const auto &trial = *static_cast<Trial *>(ctx);
    if (pattern == Pattern::Idle) {
        write(trial, kInternal, trial.internal);
        write(trial, kScrambler, trial.scrambler);
        write(trial, kFraming, trial.framing);
        write(trial, kPhy, trial.phy);
        write(trial, kPrbs, trial.prbs & ~1u);
        write(trial, kLink, read(trial, kLink) | kTrained);
    } else {
        const uint32_t select = pattern == Pattern::Tps4 ? 3 : pattern == Pattern::Tps3 ? 2 : 0;
        write(trial, kPattern, select);
        write(trial, kLink, read(trial, kLink) & ~kTrained);
        write(trial, kPhy, trial.phy & ~0x10000u);
        write(trial, kPrbs, trial.prbs & ~1u);
    }
    return true;
}
inline bool driveLanes(void *ctx, const LaneDrive (&lanes)[4]) {
    const auto &trial = *static_cast<Trial *>(ctx);
    return phyCommand(trial, PhyAction::LaneDrive, static_cast<uint8_t>(lanes[0].swing | (lanes[0].emphasis << 3)));
}
inline void trainingDelay(void *ctx, unsigned us) { delay(*static_cast<Trial *>(ctx), us); }

inline bool streamIs(const Trial &trial, bool active) {
    for (unsigned attempt = 0; attempt < 100; ++attempt) {
        if (bool(read(trial, kStream) & kStreamActive) == active) return true;
        delay(trial, 2000);
    }
    return false;
}

inline bool validateLink(Trial &trial, uint8_t rate) {
    uint8_t settings[2], status[6];
    return receiverRead(&trial, 0x100, settings, sizeof(settings)) &&
           settings[0] == rate && (settings[1] & 0x1f) == 4 &&
           receiverRead(&trial, 0x202, status, sizeof(status)) &&
           allLanesHave(status, 7) && (status[2] & 1);
}

inline bool snapshot(Trial &trial) {
    if (read(trial, 0x4fea) != 3999 || read(trial, 0x4fef) != 2221 ||
        read(trial, 0x4f8b) != 0xfff00000 || (read(trial, 0x5672) & 0x101) != 0x101 ||
        (read(trial, 0x5872) & 1) || read(trial, 0x56cb) != 3 ||
        (read(trial, 0x64c0) & 1) || (read(trial, 0x65d4) & 1) ||
        !streamIs(trial, true) || !validateLink(trial, 0x14)) return false;
    trial.stream = read(trial, kStream) & ~kStreamActive;
    trial.mnControl = read(trial, kMnControl);
    trial.m = read(trial, kM);
    trial.n = read(trial, kN);
    trial.framing = read(trial, kFraming);
    trial.phy = read(trial, kPhy);
    trial.internal = read(trial, kInternal);
    trial.prbs = read(trial, kPrbs);
    trial.scrambler = read(trial, kScrambler);
    return (trial.stream & 1) && trial.mnControl == 0x100 && trial.n == 0x8000 &&
           trial.m >= 0x7d00 && trial.m < 0x8000 && !(trial.phy & 0x70) &&
           receiverRead(&trial, 0x107, &trial.downspread, 1);
}

inline uint32_t mForRate(uint32_t originalM, uint8_t rate) {
    return rate == 0x14 ? originalM : (originalM * 0x14 + rate / 2) / rate;
}

inline bool resetDigFifo(const Trial &trial, uint32_t fifo, bool reset) {
    write(trial, kDigFifo, fifo | (reset ? 2 : 0));
    if (!(read(trial, kDigFeControl) & kDigFeClockOn)) {
        delay(trial, 10);
        return false;
    }
    for (unsigned attempt = 0; attempt < 50; ++attempt) {
        if (bool(read(trial, kDigFifo) & kDigFifoResetDone) == reset) return true;
        delay(trial, 1000);
    }
    return false;
}

inline bool blankStream(const Trial &trial) {
    write(trial, kStream, trial.stream & ~1u);
    if (!streamIs(trial, false)) {
        trial.report("Stream did not blank", read(trial, kStream));
        return false;
    }
    write(trial, kSteerFifo, read(trial, kSteerFifo) | 1);
    write(trial, kDigFifo, read(trial, kDigFifo) & ~1u);
    return true;
}

inline bool enableStreamWithM(const Trial &trial, uint32_t m) {
    write(trial, kMnControl, trial.mnControl & ~0x100u);
    write(trial, kN, trial.n);
    write(trial, kM, m);
    write(trial, kMnControl, trial.mnControl);

    // Prime the DP steer FIFO and resynchronize the upstream DIG FIFO.
    const uint32_t stream = trial.stream | kKeepout;
    write(trial, kStream, stream & ~1u);
    if (!streamIs(trial, false)) return false;
    const uint32_t steer = read(trial, kSteerFifo) & ~1u;
    write(trial, kSteerFifo, steer | 1);
    delay(trial, 10);
    write(trial, kSteerFifo, steer);
    delay(trial, 100);
    write(trial, kStream, stream);

    const uint32_t fifo = (read(trial, kDigFifo) & ~0x3010007fu) | (7u << 2);
    write(trial, kDigFifo, fifo);
    const bool reset = resetDigFifo(trial, fifo, true);
    const bool released = resetDigFifo(trial, fifo, false);
    write(trial, kDigFifo, fifo | 1);
    const bool active = streamIs(trial, true);
    write(trial, kStream, trial.stream);
    if (!reset || !released) trial.report("DIG FIFO reset or release did not acknowledge", read(trial, kDigFifo));
    return active && reset && released;
}

inline bool enableStream(const Trial &trial, uint8_t rate) {
    return enableStreamWithM(trial, mForRate(trial.m, rate));
}

inline bool retrain(Trial &trial, uint8_t rate) {
    if (rate != 0x14 && rate != 0x1e) return false;
    if (read(trial, kStream) & 0x10001) return false;
    write(trial, kLink, read(trial, kLink) & ~kTrained);
    if (!phyCommand(trial, PhyAction::Off)) return false;
    delay(trial, 20000);
    trial.rate = rate;
    if (!phyCommand(trial, PhyAction::On)) return false;

    const LinkIo io{&trial, receiverRead, receiverWrite, sourcePattern, driveLanes, trainingDelay};
    if (!writeByte(io, 0x107, trial.downspread)) return false;
    const Result trained = trainLink(io, rate);
    if (trained != Result::Success || !validateLink(trial, rate)) {
        trial.report("Link training failed", static_cast<uint32_t>(trained));
        return false;
    }
    return true;
}

inline bool switchRate(Trial &trial, uint8_t rate) {
    if (!blankStream(trial) || !retrain(trial, rate)) return false;
    if (!enableStream(trial, rate)) {
        trial.report("Stream did not reactivate", read(trial, kStream));
        return false;
    }
    return validateLink(trial, rate);
}

// Used if blanking fails before training or retraining the baseline link fails.
// Reassert the original programming as a best-effort recovery before reporting failure.
inline void restoreStream(const Trial &trial) {
    enableStream(trial, 0x14);
}

} // namespace phxdp::primary
