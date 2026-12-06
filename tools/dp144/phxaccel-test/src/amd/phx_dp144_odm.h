#ifndef PHX_DP144_ODM_H
#define PHX_DP144_ODM_H

#include <stdint.h>

namespace phxdp {

struct OdmFields {
    uint32_t memorySelection;
    uint32_t dataSources;
    uint32_t widthControl;
    uint32_t formatControl;
    uint32_t bytesPerPixel;
};

// OTG0 combines output pipes 0 and 3. Each pipe feeds two 960-pixel RGB DSC
// slices at 16 compressed bits/pixel. These are just the writable field values;
// the caller owns the locked update and saves/restores the previous state.
constexpr OdmFields auBox4k144Odm() {
    constexpr uint32_t firstPipe = 0;
    constexpr uint32_t secondPipe = 3;
    constexpr uint32_t segmentWidth = 1920;
    constexpr uint32_t sliceWidth = 960;
    constexpr uint32_t bytesPerPixelU3_28 = 2u << 28;
    return {
        (1u << (firstPipe * 2)) | (1u << (secondPipe * 2)),
        1u | (firstPipe << 16) | (secondPipe << 20),
        segmentWidth | (sliceWidth << 16),
        1u << 4,
        bytesPerPixelU3_28,
    };
}

} // namespace phxdp

#endif
