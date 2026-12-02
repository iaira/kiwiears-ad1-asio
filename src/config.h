#pragma once

#include <cstdint>

namespace kiwiears {

struct DriverConfig {
    bool     exclusiveMode         = true;
    uint32_t preferredBufferFrames = 256;
    uint32_t bitDepth              = 32;    // 32, 24, or 16 (for Exclusive mode)
    bool     enableInput           = true;  // 1 mono mic input @ 48 kHz (+ graceful fallback)
    bool     matchHardwareBuffer   = false;

    bool operator==(const DriverConfig& o) const noexcept {
        return exclusiveMode == o.exclusiveMode &&
               preferredBufferFrames == o.preferredBufferFrames &&
               bitDepth == o.bitDepth &&
               enableInput == o.enableInput &&
               matchHardwareBuffer == o.matchHardwareBuffer;
    }
    bool operator!=(const DriverConfig& o) const noexcept { return !(*this == o); }
};

DriverConfig loadDriverConfig();
bool saveDriverConfig(const DriverConfig& cfg);

} // namespace kiwiears
