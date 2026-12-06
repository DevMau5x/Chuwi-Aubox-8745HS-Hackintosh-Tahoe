#pragma once

#include <stddef.h>
#include <stdint.h>
#include "phx_dp144_scanout.h"

namespace phxdp::aux1 {

// DCN 3.1.4 DP_AUX1 is routed to the full-size DP connector on the AuBox.
constexpr uint32_t kHpd = 0x53dc;
constexpr uint32_t kControl = 0x542c;
constexpr uint32_t kSwControl = 0x542d;
constexpr uint32_t kArb = 0x542e;
constexpr uint32_t kInterrupt = 0x542f;
constexpr uint32_t kStatus = 0x5430;
constexpr uint32_t kData = 0x5432;
constexpr uint32_t kDone = 1;
constexpr uint32_t kAckDone = 2;
constexpr uint32_t kHpdSense = 2;
constexpr uint32_t kSwRequest = 0x10000;
constexpr uint32_t kSwRelease = 0x20004;
constexpr uint32_t kArbStatus = 0x0c;
constexpr uint32_t kSwOwner = 0x04;
constexpr uint32_t kDmcubOwner = 0x08;
// The RX minimum-count bit (0x1000) is for hardware diagnostics and can be set on an ACK.
constexpr uint32_t kRxErrors = 0x007f6f80;

enum class Reply { Ack, Defer, Error };

inline Reply transfer(const ScanoutIo &io, uint32_t address, const uint8_t *tx, uint8_t *rx, size_t count) {
    using scanout::read;
    using scanout::write;
    if (!count || count > 16 || address > 0xfffff || (tx == nullptr) == (rx == nullptr) ||
        !(read(io, kHpd) & kHpdSense) || !(read(io, kControl) & 1) ||
        (read(io, kArb) & kArbStatus) == kDmcubOwner) return Reply::Error;

    write(io, kArb, kSwRequest);
    for (unsigned attempt = 0; attempt < 100; ++attempt) {
        if ((read(io, kArb) & kArbStatus) == kSwOwner) break;
        io.delayUs(io.context, 10);
    }
    if ((read(io, kArb) & kArbStatus) != kSwOwner) {
        write(io, kArb, kSwRelease);
        return Reply::Error;
    }

    write(io, kInterrupt, read(io, kInterrupt) | kAckDone);
    for (unsigned attempt = 0; attempt < 100; ++attempt) {
        if (!(read(io, kStatus) & kDone)) break;
        io.delayUs(io.context, 10);
    }

    Reply result = Reply::Error;
    if (!(read(io, kStatus) & kDone)) {
        const uint8_t header[] = {
            static_cast<uint8_t>((tx ? 0x80 : 0x90) | (address >> 16)),
            static_cast<uint8_t>(address >> 8), static_cast<uint8_t>(address), static_cast<uint8_t>(count - 1),
        };
        const uint32_t bytes = static_cast<uint32_t>(4 + (tx ? count : 0));
        write(io, kSwControl, bytes << 16);
        for (uint32_t i = 0; i < bytes; ++i) {
            const uint8_t value = i < 4 ? header[i] : tx[i - 4];
            write(io, kData, 0x80000000u | (i << 16) | (uint32_t(value) << 8));
        }
        write(io, kSwControl, (bytes << 16) | 1);
        uint32_t status = 0;
        for (unsigned attempt = 0; attempt < 200; ++attempt) {
            status = read(io, kStatus);
            if (status & kDone) break;
            io.delayUs(io.context, 10);
        }
        const auto readByte = [&](unsigned index) {
            write(io, kData, 0x80000001u | (index << 16));
            return static_cast<uint8_t>(read(io, kData) >> 8);
        };
        const unsigned returned = (status >> 24) & 0x1f;
        if ((status & kDone) && !(status & kRxErrors) && returned) {
            const uint8_t ack = readByte(0) >> 4;
            if (ack == 2) result = Reply::Defer;
            if (!ack && returned == 1 + (rx ? count : 0)) {
                if (rx) for (unsigned i = 0; i < count; ++i) rx[i] = readByte(i + 1);
                result = Reply::Ack;
            }
        }
    }
    write(io, kInterrupt, read(io, kInterrupt) | kAckDone);
    write(io, kArb, kSwRelease);
    return result;
}

inline bool native(const ScanoutIo &io, uint32_t address, const uint8_t *tx, uint8_t *rx, size_t count) {
    for (unsigned attempt = 0; attempt < 8; ++attempt) {
        const Reply result = transfer(io, address, tx, rx, count);
        if (result != Reply::Defer) return result == Reply::Ack;
        io.delayUs(io.context, 400);
    }
    return false;
}

} // namespace phxdp::aux1
