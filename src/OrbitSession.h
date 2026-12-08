#pragma once

#include <cstdint>

namespace idle_camera {

enum class RestoreResult { Restored, Released, Failed };
enum class OrbitEvent { None, Started, Restored, Released, StartFailed, PlaybackFailed, RestoreFailed };

class OrbitSession {
public:
    template<class Backend>
    OrbitEvent Tick(std::uint64_t now, bool allowed, bool ready, std::uintptr_t car,
                    Backend& backend) {
        if (faulted_) return OrbitEvent::None;
        if (active_) {
            if (!allowed || !ready || car != car_ || now < lastTick_ || !backend.Owns())
                return Cancel(backend);
            lastTick_ = now;
            if (!backend.Update()) {
                const auto stopped = Cancel(backend);
                return stopped == OrbitEvent::RestoreFailed ? stopped : OrbitEvent::PlaybackFailed;
            }
            return OrbitEvent::None;
        }
        if (!ready || !car) {
            attempted_ = false;
            return OrbitEvent::None;
        }
        if (!allowed) return OrbitEvent::None;
        if (attempted_) return OrbitEvent::None;
        attempted_ = true;
        if (!backend.Start()) {
            active_ = backend.HasLease();
            faulted_ = active_;
            return OrbitEvent::StartFailed;
        }
        active_ = true;
        car_ = car;
        lastTick_ = now;
        return OrbitEvent::Started;
    }

    template<class Backend>
    OrbitEvent Cancel(Backend& backend) {
        if (!active_) return OrbitEvent::None;
        const auto result = backend.Stop();
        if (result == RestoreResult::Failed) {
            faulted_ = true;
            return OrbitEvent::RestoreFailed;
        }
        active_ = false;
        faulted_ = false;
        // A transition must not immediately re-enter while an old ready sample remains.
        attempted_ = true;
        return result == RestoreResult::Restored ? OrbitEvent::Restored : OrbitEvent::Released;
    }

    bool Active() const { return active_; }
    bool Faulted() const { return faulted_; }

private:
    bool active_ = false;
    bool attempted_ = false;
    bool faulted_ = false;
    std::uintptr_t car_ = 0;
    std::uint64_t lastTick_ = 0;
};

} // namespace idle_camera
