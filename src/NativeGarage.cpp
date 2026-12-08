#include "NativeGarage.h"
#include "NativeShared.h"
#include "GaragePlayback.h"
#include "GarageRebind.h"

#include <cmath>
#include <cstring>

namespace idle_camera {
namespace {

constexpr std::uintptr_t kLookup = 0x971870;
constexpr std::uintptr_t kComponentVtable = 0x2C8F538;
constexpr std::uintptr_t kLoad = 0x4DA4D0;
constexpr std::uintptr_t kPlay = 0x4DBFA0;
constexpr std::uintptr_t kStop = 0x4DF620;
constexpr std::uintptr_t kUnload = 0x4DF750;
constexpr std::uintptr_t kGetScene = 0x4DFBF0;
constexpr std::uintptr_t kSceneReady = 0x17468F0;
constexpr std::uint64_t kLoadTimeoutMs = 10000;

template<class T>
T Read(std::uintptr_t address) {
    return *reinterpret_cast<const T*>(address);
}

struct NativeString {
    union {
        char small[16];
        const char* pointer;
    } value{};
    std::size_t length = 0;
    std::size_t capacity = 15;

    explicit NativeString(const char* text) : length(std::strlen(text)) {
        if (length <= 15) std::memcpy(value.small, text, length + 1);
        else {
            value.pointer = text;
            capacity = length;
        }
    }
};
static_assert(sizeof(NativeString) == 32);

} // namespace

bool NativeGarage::Configure(unsigned char* base) {
    base_ = base;
    __try {
        const unsigned char lookup[] = {0x40, 0x57, 0x48, 0x83, 0xEC, 0x50,
                                        0x48, 0xC7, 0x44, 0x24, 0x28};
        const unsigned char load[] = {0x4C, 0x8B, 0xDC, 0x41, 0x56, 0x48, 0x81, 0xEC, 0x90};
        const unsigned char play[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48,
                                      0x83, 0xB9, 0x00, 0x03, 0x00, 0x00, 0x00};
        const unsigned char stop[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x83,
                                      0xB9, 0x14, 0x03, 0x00, 0x00, 0x04};
        const unsigned char unload[] = {0x48, 0x8D, 0x15, 0xD9, 0x8B, 0x96, 0x01,
                                        0xE9};
        const unsigned char scene[] = {0x40, 0x57, 0x48, 0x83, 0xEC, 0x40,
                                       0x48, 0xC7, 0x44, 0x24, 0x20};
        const unsigned char ready[] = {0x40, 0x57, 0x48, 0x83, 0xEC, 0x20,
                                       0x48, 0x8B, 0xF9, 0x48, 0x8B, 0x49, 0x58};
        if (!base || std::memcmp(base + kLookup, lookup, sizeof lookup) ||
            std::memcmp(base + kLoad, load, sizeof load) ||
            std::memcmp(base + kPlay, play, sizeof play) ||
            std::memcmp(base + kStop, stop, sizeof stop) ||
            std::memcmp(base + kUnload, unload, sizeof unload) ||
            std::memcmp(base + kGetScene, scene, sizeof scene) ||
            std::memcmp(base + kSceneReady, ready, sizeof ready))
            return Fail("unsupported or modified native garage code");
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return Fail("garage signature read fault");
    }
    configured_ = true;
    error_ = "none";
    stage_ = "waiting for dedicated component";
    return true;
}

bool NativeGarage::Execute(Operation operation) {
    if (!configured_ || (faulted_ && operation != Operation::Stop)) return false;
    __try {
        NativeShared shared;
        NativeString entity("track_route/idlecamera_cinematic");
        NativeString component("camera");
        __try {
            reinterpret_cast<void* (*)(NativeShared*, const NativeString*, const NativeString*)>(
                base_ + kLookup)(&shared, &entity, &component);
            return Perform(operation, reinterpret_cast<std::uintptr_t>(shared.object));
        } __finally {
            ReleaseNativeShared(&shared);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return Fail("native garage lookup/resource operation fault");
    }
}

bool NativeGarage::PrepareUnsafe(std::uintptr_t component) {
    const auto now = GetTickCount64();
    if (timing_ && now < lastTick_) return Fail("garage loading clock discontinuity");
    if (!timing_ || component != component_) {
        timing_ = true;
        startedAt_ = now;
        component_ = component;
        scene_ = 0;
        requested_ = false;
        preparedCar_ = requestedCar_;
        loadState_ = -1;
        duration_ = 0;
    }
    lastTick_ = now;
    if (scene_ && !refreshRequested_ && preparedCar_ == requestedCar_ && SameScene(component)) {
        stage_ = "ready";
        return true;
    }
    if (!scene_ && now - startedAt_ >= kLoadTimeoutMs)
        return Fail("garage scene/component did not become ready within 10 seconds");
    if (!component) {
        stage_ = "waiting for dedicated component";
        return false;
    }
    if (Read<std::uintptr_t>(component) != reinterpret_cast<std::uintptr_t>(base_) + kComponentVtable)
        return Fail("dedicated component has an unsupported type");
    // This native play branch rewrites every car's presentation index.
    if (Read<unsigned char>(component + 0x268) != 0)
        return Fail("garage component requests unsafe grid-index changes");
    const int state = Read<int>(component + 0x314);
    loadState_ = state;
    if (state < 0 || state > 4) return Fail("invalid garage component load state");
    const bool refreshRequired = refreshRequested_ || preparedCar_ != requestedCar_;
    const auto preliminary = ClassifyGarageRebind(refreshRequired, state, false, false);
    if (preliminary == GarageRebind::AdoptUnloaded) {
        preparedCar_ = requestedCar_;
        refreshRequested_ = false;
    }
    if (preliminary == GarageRebind::WaitForLoad) {
        stage_ = "waiting for previous scene load before refresh";
        return false;
    }
    if (state == 0) {
        if (requested_) return Fail("garage component unexpectedly returned to unloaded state");
        requested_ = true;
        stage_ = "loading camera-only garage scene";
        reinterpret_cast<void (*)(void*, unsigned)>(base_ + kLoad)(
            reinterpret_cast<void*>(component), 0x60000);
        return false;
    }
    if (state != 4) {
        stage_ = "waiting for garage resource";
        return false;
    }
    if (!Read<std::uintptr_t>(component + 0x300))
        return Fail("garage load completed without a scene resource");
    const auto scene = reinterpret_cast<std::uintptr_t>(
        reinterpret_cast<void* (*)(void*)>(base_ + kGetScene)(reinterpret_cast<void*>(component)));
    if (!scene) return Fail("garage scene accessor returned no scene");
    if (!refreshRequired && (!scene_ || scene_ != scene) &&
        !reinterpret_cast<bool (*)(void*)>(base_ + kSceneReady)(reinterpret_cast<void*>(scene))) {
        stage_ = "waiting for garage scene bindings";
        return false;
    }
    const auto data = Read<std::uintptr_t>(scene + 0x68);
    if (!data && refreshRequired && !scene_) {
        stage_ = "waiting for previous scene before refresh";
        return false;
    }
    const float duration = data ? Read<float>(data + 0x48) : 0;
    duration_ = duration;
    if (!std::isfinite(duration) || std::fabs(duration - 71.2f) > 0.01f)
        return Fail("loaded scene is not the expected 71.2-second garage sequence");
    if (refreshRequired) {
        const float speed = Read<float>(scene + 0xD0);
        const float targetSpeed = Read<float>(scene + 0xD4);
        const bool owned = (!scene_ || scene_ == scene) && (requested_ || scene_ != 0);
        const bool stopped = !active_ && std::isfinite(speed) && std::isfinite(targetSpeed) &&
            speed == 0 && targetSpeed == 0;
        if (ClassifyGarageRebind(true, state, owned, stopped) != GarageRebind::Reload)
            return Fail("cannot safely refresh the previous garage scene");
        reinterpret_cast<void (*)(void*)>(base_ + kUnload)(reinterpret_cast<void*>(component));
        if (Read<int>(component + 0x314) != 0 || Read<std::uintptr_t>(component + 0x300))
            return Fail("garage scene did not unload for fresh idle position");
        preparedCar_ = requestedCar_;
        refreshRequested_ = false;
        scene_ = 0;
        requested_ = false;
        loadState_ = 0;
        duration_ = 0;
        startedAt_ = now;
        stage_ = "reloading garage scene for fresh idle position";
        return false;
    }
    scene_ = scene;
    stage_ = "ready";
    return true;
}

bool NativeGarage::SameScene(std::uintptr_t component) {
    if (!component || component != component_ ||
        Read<std::uintptr_t>(component) != reinterpret_cast<std::uintptr_t>(base_) + kComponentVtable ||
        Read<int>(component + 0x314) != 4 || !Read<std::uintptr_t>(component + 0x300))
        return false;
    return reinterpret_cast<std::uintptr_t>(
        reinterpret_cast<void* (*)(void*)>(base_ + kGetScene)(reinterpret_cast<void*>(component))) == scene_;
}

bool NativeGarage::Perform(Operation operation, std::uintptr_t component) {
    if (operation == Operation::Prepare) return PrepareUnsafe(component);
    if (!SameScene(component)) {
        if (operation == Operation::Stop) {
            stopReleased_ = true;
            active_ = false;
            stage_ = "scene ownership released";
            return true;
        }
        error_ = "dedicated garage scene ownership changed";
        return false;
    }
    if (operation == Operation::Stop && !active_) return true;
    if (Read<unsigned char>(component + 0x268) != 0)
        return Fail("garage component grid-index setting changed");
    const float speed = Read<float>(scene_ + 0xD0);
    const float targetSpeed = Read<float>(scene_ + 0xD4);
    if (!std::isfinite(speed) || !std::isfinite(targetSpeed))
        return Fail("invalid garage playback state");
    if (operation == Operation::Start) {
        if (active_ || speed != 0 || targetSpeed != 0)
            return Fail("garage scene is already playing without this mod's lease");
        active_ = true;
        reinterpret_cast<void (*)(void*)>(base_ + kPlay)(reinterpret_cast<void*>(component));
        if (Read<float>(scene_ + 0xD0) == 0 && Read<float>(scene_ + 0xD4) == 0)
            return Fail("native garage play request did not take");
        loops_ = 0;
        lastTime_ = 0;
        stage_ = "playing exact garage sequence";
        return true;
    }
    if (operation == Operation::Stop) {
        reinterpret_cast<void (*)(void*)>(base_ + kStop)(reinterpret_cast<void*>(component));
        if (Read<float>(scene_ + 0xD0) != 0 || Read<float>(scene_ + 0xD4) != 0)
            return Fail("native garage stop did not take");
        active_ = false;
        stage_ = faulted_ ? "stopped; restart required" : "ready";
        return true;
    }
    if (!active_) return false;
    const auto data = Read<std::uintptr_t>(scene_ + 0x68);
    if (!data) return Fail("garage timeline disappeared");
    const float time = Read<float>(data + 0x54);
    const auto playback = ClassifyGaragePlayback(Read<float>(data + 0x48), time, speed, targetSpeed);
    if (playback == GaragePlayback::Invalid) return Fail("invalid garage timeline or playback speed");
    if (playback == GaragePlayback::Stopped) {
        error_ = "garage scene stopped or paused before its timeline ended";
        return false;
    }
    if (operation == Operation::Update) {
        if (lastTime_ > duration_ - 1 && time < 1) ++loops_;
        lastTime_ = time;
    }
    if (playback == GaragePlayback::Ended) {
        if (operation == Operation::Update) {
            reinterpret_cast<void (*)(void*)>(base_ + kPlay)(reinterpret_cast<void*>(component));
            if (Read<float>(scene_ + 0xD0) == 0 && Read<float>(scene_ + 0xD4) == 0)
                return Fail("native garage timeline restart did not take");
            ++loops_;
            lastTime_ = 0;
        }
    }
    return true;
}

bool NativeGarage::Prepare(std::uintptr_t car) {
    requestedCar_ = car;
    return Execute(Operation::Prepare);
}
bool NativeGarage::Start() { return Execute(Operation::Start); }
bool NativeGarage::Owns() { return Execute(Operation::Owns); }
bool NativeGarage::Update() { return Execute(Operation::Update); }
bool NativeGarage::Stop() {
    stopReleased_ = false;
    return Execute(Operation::Stop);
}

} // namespace idle_camera
