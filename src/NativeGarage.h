#pragma once

#include <cstdint>

namespace idle_camera {

class NativeGarage {
public:
    bool Configure(unsigned char* base);
    void Refresh() { refreshRequested_ = true; }
    bool Prepare(std::uintptr_t car);
    bool Start();
    bool Owns();
    bool Update();
    bool Stop();
    bool HasLease() const { return active_; }
    bool StopReleased() const { return stopReleased_; }
    bool Faulted() const { return faulted_; }
    const char* Error() const { return error_; }
    const char* Stage() const { return stage_; }
    int LoadState() const { return loadState_; }
    float Duration() const { return duration_; }
    std::uint64_t CompletedLoops() const { return loops_; }

private:
    enum class Operation { Prepare, Start, Owns, Update, Stop };
    bool Execute(Operation operation);
    bool Perform(Operation operation, std::uintptr_t component);
    bool PrepareUnsafe(std::uintptr_t component);
    bool SameScene(std::uintptr_t component);
    bool Fail(const char* message) {
        error_ = message;
        stage_ = "failed";
        faulted_ = true;
        return false;
    }

    unsigned char* base_ = nullptr;
    std::uintptr_t component_ = 0;
    std::uintptr_t scene_ = 0;
    std::uintptr_t preparedCar_ = 0;
    std::uintptr_t requestedCar_ = 0;
    std::uint64_t startedAt_ = 0;
    std::uint64_t lastTick_ = 0;
    bool configured_ = false;
    bool active_ = false;
    bool stopReleased_ = false;
    bool faulted_ = false;
    bool requested_ = false;
    bool refreshRequested_ = false;
    bool timing_ = false;
    int loadState_ = -1;
    float duration_ = 0;
    float lastTime_ = 0;
    std::uint64_t loops_ = 0;
    const char* error_ = "garage backend not configured";
    const char* stage_ = "not configured";
};

} // namespace idle_camera
