#pragma once

#include <cmath>
#include <cstdint>

namespace idle_camera {

constexpr std::uint64_t kIdleDelayMs = 20000;
constexpr int kMinDelaySeconds = 10;
constexpr int kMaxDelaySeconds = 60;
constexpr int kDelayStepSeconds = 5;
constexpr std::uint64_t kMaxGapMs = 250;
constexpr float kStationarySpeedMps = 0.05f;
constexpr float kControlDeadzone = 0.02f;

struct Sample {
    std::uint64_t capturedAt = 0;
    std::uintptr_t car = 0;
    float speed = 0;
    float throttle = 0;
    float brake = 0;
    float steer = 0;
    bool valid = false;
};

enum class State {
    Disabled,
    Ineligible,
    Unavailable,
    Invalid,
    Activity,
    Moving,
    Waiting,
    Ready
};

inline const char* StateName(State state) {
    switch (state) {
    case State::Disabled: return "disabled";
    case State::Ineligible: return "HUD/focus/native freeroam gate blocked";
    case State::Unavailable: return "telemetry unavailable or stale";
    case State::Invalid: return "invalid telemetry";
    case State::Activity: return "player activity or input unavailable";
    case State::Moving: return "car moving";
    case State::Waiting: return "waiting for idle delay";
    case State::Ready: return "idle threshold reached";
    }
    return "invalid detector state";
}

struct Result {
    State state = State::Unavailable;
    std::uint64_t elapsedMs = 0;
};

inline bool ValidDelaySeconds(float seconds) {
    return std::isfinite(seconds) && seconds >= kMinDelaySeconds &&
        seconds <= kMaxDelaySeconds &&
        std::fmod(seconds - kMinDelaySeconds, static_cast<float>(kDelayStepSeconds)) == 0;
}

inline bool HudAllowsIdle(bool onScreen, bool hidden, bool ownHold, bool active) {
    return onScreen && (!hidden || (ownHold && active));
}

inline State ClassifySample(std::uint64_t now, const Sample& sample, bool activity) {
    if (!sample.valid || !sample.car || sample.capturedAt > now ||
        now - sample.capturedAt > kMaxGapMs)
        return State::Unavailable;
    if (!std::isfinite(sample.speed) || !std::isfinite(sample.throttle) ||
        !std::isfinite(sample.brake) || !std::isfinite(sample.steer) ||
        sample.throttle < 0 || sample.throttle > 1.05f ||
        sample.brake < 0 || sample.brake > 1.05f || std::fabs(sample.steer) > 1.05f)
        return State::Invalid;
    if (activity || sample.throttle > kControlDeadzone ||
        sample.brake > kControlDeadzone || std::fabs(sample.steer) > kControlDeadzone)
        return State::Activity;
    if (std::fabs(sample.speed) > kStationarySpeedMps) return State::Moving;
    return State::Waiting;
}

class IdleDetector {
public:
    bool SetDelaySeconds(float seconds) {
        if (!ValidDelaySeconds(seconds)) return false;
        const auto delay = static_cast<std::uint64_t>(seconds) * 1000;
        if (delay != delayMs_) {
            delayMs_ = delay;
            tracking_ = false;
        }
        return true;
    }

    Result Update(std::uint64_t now, const Sample& sample, bool enabled,
                  bool eligible, bool activity) {
        if (!enabled) return Reset(State::Disabled);
        if (!eligible) return Reset(State::Ineligible);
        const auto sampleState = ClassifySample(now, sample, activity);
        if (sampleState != State::Waiting) return Reset(sampleState);

        if (!tracking_ || sample.car != car_ || now < lastUpdate_ ||
            now - lastUpdate_ > kMaxGapMs) {
            startedAt_ = now;
            tracking_ = true;
        }
        car_ = sample.car;
        lastUpdate_ = now;
        const auto elapsed = now - startedAt_;
        return {elapsed >= delayMs_ ? State::Ready : State::Waiting, elapsed};
    }

private:
    Result Reset(State state) {
        tracking_ = false;
        return {state, 0};
    }

    bool tracking_ = false;
    std::uint64_t delayMs_ = kIdleDelayMs;
    std::uintptr_t car_ = 0;
    std::uint64_t startedAt_ = 0;
    std::uint64_t lastUpdate_ = 0;
};

} // namespace idle_camera
