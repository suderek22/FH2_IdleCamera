#pragma once

#include <cstdint>

namespace idle_camera {

inline bool SupportedDrivingCamera(int group, std::uintptr_t table, std::uintptr_t base) {
    if (group == 0 || group == 1) return true;
    switch (group) {
    case 2: return table == base + 0x2E78120; // DriverCam
    case 3: return table == base + 0x2E77EA8; // Hood
    case 4: return table == base + 0x2E703B0; // BumperHigh
    default: return false;
    }
}

} // namespace idle_camera
