#pragma once
#include <stdint.h>

namespace phxdp {

// DSC PPS register values per encoder for two 1920×2160 halves.
// This is an ASIC register profile, not the DisplayPort PPS packet.
inline constexpr uint32_t kAuBox4k144DscPps[23] = {
    0xad000002, 0x07803100, 0x08700780, 0x006c03c0,
    0x00000100, 0x076d000a, 0x000f00a0, 0x017b0120,
    0x00000000, 0x10f00800, 0x20001007, 0x330f0f06,
    0x382a1c0e, 0x69625446, 0x7b797770, 0x28407e7d,
    0x18a32082, 0x08c410c4, 0xf8e500e5, 0xe926f106,
    0xd927e126, 0xd148d948, 0xd18bd16a,
};

// DIG1 VPG slots 11–14 carry the PPS for the full 3840×2160 stream.
inline constexpr uint32_t kDscPpsVpgHeader = 0x007f1000;
inline constexpr uint32_t kAuBox4k144StreamPps[4][8] = {
    {0xad000012, 0x70080031, 0x6c00000f, 0x8007c003, 0xac020001, 0x6d070a00, 0x0f00a000, 0x7b012001},
    {0xf0100008, 0x00201007, 0x330f0f06, 0x382a1c0e, 0x69625446, 0x7b797770, 0x8a007e7d, 0x46190811},
    {0x82218421, 0xfe29c029, 0x7a323c32, 0x763a7832, 0xb442b642, 0x345bf452, 0x00000000, 0x00000000},
    {0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000},
};

} // namespace phxdp
