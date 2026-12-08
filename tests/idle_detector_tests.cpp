#include "IdleDetector.h"
#include "HudFallbackPolicy.h"

#include <cstdlib>
#include <iostream>
#include <limits>

using namespace idle_camera;

namespace {

void Check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

struct Fixture {
    IdleDetector detector;
    Sample sample{0, 1, 0, 0, 0, 0, true};
    std::uint64_t now = 0;

    Result Tick(std::uint64_t step = 100, bool enabled = true,
                bool eligible = true, bool activity = false) {
        now += step;
        sample.capturedAt = now;
        return detector.Update(now, sample, enabled, eligible, activity);
    }

    void Prime() {
        Tick(0);
        for (int i = 0; i < 199; ++i) Tick();
    }
};

void ExactThresholdAndCancellation() {
    Fixture f;
    f.Prime();
    const auto before = f.Tick(99);
    Check(before.state == State::Waiting && before.elapsedMs == 19999,
          "must not trigger at 19,999 ms");
    const auto ready = f.Tick(1);
    Check(ready.state == State::Ready && ready.elapsedMs == 20000,
          "must trigger at exactly 20,000 ms");
    Check(f.Tick().state == State::Ready, "candidate remains ready while still idle");
    Check(f.Tick(1, true, true, true).state == State::Activity,
          "input cancels an active candidate");
    Check(f.Tick().elapsedMs == 0, "input cancellation starts a new countdown");

    Fixture boundary;
    boundary.Prime();
    Check(boundary.Tick(100, true, true, true).state == State::Activity,
          "input wins over reaching the threshold on the same tick");
}

void MovementAndControls() {
    Fixture f;
    f.Prime();
    f.sample.speed = -0.051f;
    Check(f.Tick().state == State::Moving, "reverse movement resets countdown");
    f.sample.speed = 0.051f;
    Check(f.Tick().state == State::Moving, "forward movement resets countdown");
    f.sample.speed = kStationarySpeedMps;
    Check(f.Tick().elapsedMs == 0, "stationary tolerance includes its boundary");
    f.sample.throttle = 0.021f;
    Check(f.Tick().state == State::Activity, "throttle counts as activity");
    f.sample.throttle = 0;
    f.sample.brake = 0.021f;
    Check(f.Tick().state == State::Activity, "brake counts as activity");
    f.sample.brake = 0;
    f.sample.steer = -0.021f;
    Check(f.Tick().state == State::Activity, "negative steering counts as activity");
    f.sample.steer = kControlDeadzone;
    Check(f.Tick().state == State::Waiting, "control deadzone includes its boundary");
}

void LifecycleResets() {
    Fixture f;
    f.Prime();
    Check(f.Tick(100, true, false).state == State::Ineligible,
          "HUD/focus loss blocks countdown");
    Check(f.Tick().elapsedMs == 0, "time under menus must not count");
    Check(f.Tick(100, false).state == State::Disabled, "disable blocks countdown");
    Check(f.Tick().elapsedMs == 0, "re-enable starts from zero");
    f.Prime();
    ++f.sample.car;
    Check(f.Tick().elapsedMs == 0, "car replacement starts from zero");
    Check(f.Tick(kMaxGapMs + 1).elapsedMs == 0,
          "worker stall or suspend must not count as idle time");
    f.now = 0;
    Check(f.Tick(0).elapsedMs == 0, "clock reversal resets countdown");
}

void BadTelemetry() {
    Fixture f;
    f.Prime();
    f.now += kMaxGapMs + 1;
    Check(f.detector.Update(f.now, f.sample, true, true, false).state == State::Unavailable,
          "stale telemetry cannot trigger");
    f.sample.capturedAt = f.now + 1;
    Check(f.detector.Update(f.now, f.sample, true, true, false).state == State::Unavailable,
          "future telemetry is rejected");
    f.sample.valid = false;
    Check(f.Tick().state == State::Unavailable, "failed memory read blocks countdown");
    f.sample.valid = true;
    f.sample.car = 0;
    Check(f.Tick().state == State::Unavailable, "missing car blocks countdown");
    f.sample.car = 1;
    f.sample.capturedAt = f.now - kMaxGapMs;
    Check(f.detector.Update(f.now, f.sample, true, true, false).state == State::Waiting,
          "telemetry age tolerance includes its boundary");
    f.sample.speed = std::numeric_limits<float>::quiet_NaN();
    Check(f.Tick().state == State::Invalid, "NaN cannot look stationary");
    f.sample.speed = std::numeric_limits<float>::infinity();
    Check(f.Tick().state == State::Invalid, "infinite speed is invalid");
    f.sample.speed = 0;
    f.sample.throttle = -1;
    Check(f.Tick().state == State::Invalid, "invalid controls are rejected");
    f.sample.throttle = 0;
    Check(f.Tick().elapsedMs == 0, "recovery from invalid telemetry restarts countdown");
}

void ConfigurableDelay() {
    for (int seconds = 10; seconds <= 60; seconds += 5) {
        Fixture f;
        Check(f.detector.SetDelaySeconds(static_cast<float>(seconds)), "accept every slider stop");
        f.Tick(0);
        const auto threshold = static_cast<std::uint64_t>(seconds) * 1000;
        while (f.now + 100 < threshold) f.Tick();
        Check(f.Tick(99).state == State::Waiting, "do not trigger 1 ms before configured delay");
        const auto ready = f.Tick(1);
        Check(ready.state == State::Ready && ready.elapsedMs == threshold,
              "trigger at the exact configured delay for every slider stop");
    }
    Fixture changed;
    changed.Prime();
    Check(changed.detector.SetDelaySeconds(10), "accept shorter delay");
    Check(changed.Tick().elapsedMs == 0, "changing delay restarts rather than activating immediately");
    changed.Tick();
    Check(changed.detector.SetDelaySeconds(10) && changed.Tick().elapsedMs == 200,
          "unchanged delay preserves countdown progress");
    Check(changed.detector.SetDelaySeconds(60) && changed.Tick().elapsedMs == 0,
          "longer delay also resets progress");
    for (const float invalid : {0.0f, 9.0f, 11.0f, 12.5f, 61.0f,
                               std::numeric_limits<float>::quiet_NaN(),
                               std::numeric_limits<float>::infinity()})
        Check(!changed.detector.SetDelaySeconds(invalid), "reject out-of-range and off-grid delays");
}

void HudHoldEligibility() {
    Check(HudAllowsIdle(true, false, false, false), "visible HUD permits idle detection");
    Check(!HudAllowsIdle(true, true, false, false), "external hidden HUD blocks activation");
    Check(HudAllowsIdle(true, true, true, true), "own active HUD hold does not cancel the camera");
    Check(!HudAllowsIdle(false, true, true, true), "own HUD hold cannot bypass menus or page loss");
    Check(!HudAllowsIdle(true, true, true, false), "a leftover hold cannot start another cinematic");
    Check(!HudAllowsIdle(true, true, false, true), "hidden HUD without our hold cancels playback");
}

void NativeHudFallbackPolicy() {
    Check(!HudFallbackWanted(5000, 0), "unrequested native hold is not wanted");
    Check(HudFallbackWanted(5000, 5000), "new native hold is wanted");
    Check(HudFallbackWanted(6000, 5000), "native hold lease includes one-second boundary");
    Check(!HudFallbackWanted(6001, 5000), "stale native hold expires");
    Check(!HudFallbackWanted(4999, 5000), "future renewal cannot hold HUD");
    Check(HudFallbackMayAcquire(0, 0), "both visible modules can be suspended");
    Check(!HudFallbackMayAcquire(1, 0) && !HudFallbackMayAcquire(0, 1),
          "pre-existing suspension is not acquired");
    Check(!HudFallbackMayAcquire(-1, 0) && !HudFallbackMayAcquire(0, -1),
          "unreadable suspension is not acquired");
}

} // namespace

int main() {
    ExactThresholdAndCancellation();
    MovementAndControls();
    LifecycleResets();
    BadTelemetry();
    ConfigurableDelay();
    HudHoldEligibility();
    NativeHudFallbackPolicy();
    std::cout << "Idle detector: 7 scenario groups passed.\n";
}
