#pragma once

#include <cmath>

namespace idle_camera {

enum class GaragePlayback { Invalid, Stopped, Playing, Ended };

inline GaragePlayback ClassifyGaragePlayback(float duration, float time,
                                             float speed, float pausedSpeed) {
    if (!std::isfinite(duration) || std::fabs(duration - 71.2f) > 0.01f ||
        !std::isfinite(time) || time < 0 || time > duration + 1 ||
        !std::isfinite(speed) || !std::isfinite(pausedSpeed) ||
        (speed != 0 && speed != 1) || (pausedSpeed != 0 && pausedSpeed != 1))
        return GaragePlayback::Invalid;
    if (pausedSpeed != 0) return GaragePlayback::Stopped;
    if (time > duration || (speed == 0 && time >= duration - 0.001f))
        return GaragePlayback::Ended;
    return speed == 1 ? GaragePlayback::Playing : GaragePlayback::Stopped;
}

} // namespace idle_camera
