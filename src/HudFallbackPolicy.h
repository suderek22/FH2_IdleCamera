#pragma once

#include <cstdint>

namespace idle_camera {

constexpr std::uint64_t kHudFallbackLeaseMs = 1000;

inline bool HudFallbackWanted(std::uint64_t now, std::uint64_t renewedAt) {
    return renewedAt && renewedAt <= now && now - renewedAt <= kHudFallbackLeaseMs;
}

inline bool HudFallbackMayAcquire(int firstFlag, int secondFlag) {
    return firstFlag == 0 && secondFlag == 0;
}

} // namespace idle_camera
