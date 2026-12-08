// Native replay-camera layout and selection path adapted from FH2-ANNA.
// See THIRD-PARTY-NOTICES.txt for its MIT license and pinned source reference.
#include "NativeCamera.h"
#include "NativeShared.h"
#include "GarageRestore.h"
#include "DrivingCamera.h"

#include <windows.h>

#include <cmath>
#include <cstring>

namespace idle_camera {
namespace {

constexpr std::uintptr_t kPlayerManager = 0x34ABA60;
constexpr std::uintptr_t kContextHolder = 0x34C0F40;
constexpr std::uintptr_t kContextGetter = 0x2129A0;
constexpr std::uintptr_t kViewVtableA = 0x2E6E890;
constexpr std::uintptr_t kViewVtableB = 0x2C66188;
constexpr std::uintptr_t kViewCameraGetter = 0x345500;
constexpr std::uintptr_t kDirectorVtable = 0x2C6C840;
constexpr std::uintptr_t kRelativeVtable = 0x2C6CB70;
constexpr std::uintptr_t kGroupGetter = 0x399FF0;
constexpr std::uintptr_t kSetGroup = 0xFE5780;
constexpr std::uintptr_t kSelectShot = 0xFE5E30;
constexpr std::size_t kShotSize = 0x4D0;
constexpr int kRelativeGroup = 13;
constexpr unsigned char kOrbitLabel = 17;
constexpr std::uintptr_t kPlayerResolver = 0x21E0C0;
constexpr std::uintptr_t kPlayerGetter = 0x2DA060;
constexpr std::uintptr_t kAnimationVtable = 0x2E779D8;
constexpr std::uintptr_t kCinematicCameraVtable = 0x2F3BAD0;

template<class T>
T Read(std::uintptr_t address) {
    return *reinterpret_cast<const T*>(address);
}

bool TableCount(std::uintptr_t begin, std::uintptr_t end, std::size_t stride,
                std::size_t limit, std::size_t* count) {
    if (!begin || end <= begin || (end - begin) % stride) return false;
    *count = (end - begin) / stride;
    return *count <= limit;
}

} // namespace

bool NativeCamera::Configure(unsigned char* base) {
    base_ = base;
    __try {
        const unsigned char group[] = {0x48, 0x83, 0xEC, 0x58, 0x48, 0x8D, 0x54, 0x24, 0x20};
        const unsigned char set[] = {0x40, 0x53, 0x57, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x20,
                                     0x48, 0x8B, 0x81, 0x90, 0x01, 0x00, 0x00};
        const unsigned char shot[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C,
                                      0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18};
        const unsigned char context[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B,
                                         0x49, 0x08, 0x48, 0x8B, 0xDA};
        const unsigned char view[] = {0x48, 0x8B, 0x81, 0xC0, 0x00, 0x00, 0x00, 0xC3};
        const unsigned char resolver[] = {0x48, 0x8B, 0x49, 0x48, 0x48, 0x85, 0xC9};
        const unsigned char player[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C,
                                        0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18};
        if (!base || std::memcmp(base + kGroupGetter, group, sizeof group) ||
            std::memcmp(base + kSetGroup, set, sizeof set) ||
            std::memcmp(base + kSelectShot, shot, sizeof shot) ||
            std::memcmp(base + kContextGetter, context, sizeof context) ||
            std::memcmp(base + kViewCameraGetter, view, sizeof view) ||
            std::memcmp(base + kPlayerResolver, resolver, sizeof resolver) ||
            std::memcmp(base + kPlayerGetter, player, sizeof player))
            return Fail("unsupported or modified native camera/context code");
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return Fail("native signature read fault");
    }
    error_ = "none";
    return true;
}

int NativeCamera::Group(std::uintptr_t director) {
    if (!Read<std::uintptr_t>(director + 0x1B0) ||
        !Read<std::size_t>(director + 0x1D0) || Read<std::size_t>(director + 0x1D0) > 32)
        return -1;
    const int* group = reinterpret_cast<const int* (*)(void*)>(base_ + kGroupGetter)(
        reinterpret_cast<void*>(director + 0x1B0));
    return group ? *group : -1;
}

std::uintptr_t NativeCamera::PrimaryViewUnsafe() {
    const auto base = reinterpret_cast<std::uintptr_t>(base_);
    const auto manager = Read<std::uintptr_t>(base + kPlayerManager);
    if (!manager) return 0;
    const auto simulation = Read<std::uintptr_t>(manager + 0x48);
    if (!simulation) return 0;
    const auto world = Read<std::uintptr_t>(simulation + 0x98);
    if (!world) return 0;
    const auto views = Read<std::uintptr_t>(world + 0x2D0);
    return views ? Read<std::uintptr_t>(views) : 0;
}

bool NativeCamera::CaptureUnsafe(Snapshot* snapshot) {
    const auto base = reinterpret_cast<std::uintptr_t>(base_);
    snapshot->view = PrimaryViewUnsafe();
    if (!snapshot->view) return Fail("no primary view");
    const auto viewTable = Read<std::uintptr_t>(snapshot->view);
    if ((viewTable != base + kViewVtableA && viewTable != base + kViewVtableB) ||
        Read<std::uintptr_t>(viewTable + 0x38) != base + kViewCameraGetter)
        return Fail("primary view is not supported");
    // The verified native getter at 0x345500 reads this field.
    snapshot->director = Read<std::uintptr_t>(snapshot->view + 0xC0);
    if (!snapshot->director || Read<std::uintptr_t>(snapshot->director) != base + kDirectorVtable)
        return Fail("primary camera is not the native director");
    snapshot->group = Group(snapshot->director);
    const auto groups = Read<std::uintptr_t>(snapshot->director + 0x188);
    const auto groupsEnd = Read<std::uintptr_t>(snapshot->director + 0x190);
    std::size_t groupCount = 0;
    if (!TableCount(groups, groupsEnd, 64, 32, &groupCount) ||
        groupCount <= kRelativeGroup || snapshot->group < 0 ||
        static_cast<std::size_t>(snapshot->group) >= groupCount)
        return Fail("invalid native camera groups");
    snapshot->relative = Read<std::uintptr_t>(snapshot->director + 0x2F0);
    if (!snapshot->relative || Read<std::uintptr_t>(snapshot->relative) != base + kRelativeVtable ||
        Read<std::uintptr_t>(groups + kRelativeGroup * 64 + 0x30) != snapshot->relative)
        return Fail("relative camera group is unavailable");
    snapshot->active = Read<std::uintptr_t>(snapshot->director + 0x208);
    if (snapshot->active != Read<std::uintptr_t>(
            groups + static_cast<std::size_t>(snapshot->group) * 64 + 0x30))
        return Fail("native camera is transitioning");
    const auto data = Read<std::uintptr_t>(snapshot->relative + 0x188);
    if (!data) return Fail("relative shot data is unavailable");
    const auto entries = Read<std::uintptr_t>(data + 8);
    const auto end = Read<std::uintptr_t>(data + 0x10);
    std::size_t count = 0;
    if (!TableCount(entries, end, kShotSize, 512, &count))
        return Fail("invalid native shot table");
    snapshot->selection = Read<double>(snapshot->relative + 0x748);
    if (!std::isfinite(snapshot->selection) || snapshot->selection < 0 ||
        snapshot->selection >= static_cast<double>(count) ||
        std::floor(snapshot->selection) != snapshot->selection)
        return Fail("invalid native shot selection");
    for (std::size_t i = 0; i < count; ++i) {
        const auto entry = entries + i * kShotSize;
        if (Read<unsigned char>(entry + 0x20) == label_ && Read<unsigned>(entry + 0x24) == 0) {
            snapshot->orbitIndex = i;
            return true;
        }
    }
    return Fail("requested native animated shot label is missing");
}

bool NativeCamera::ReadPlayerSampleUnsafe(Sample* sample) {
    const auto base = reinterpret_cast<std::uintptr_t>(base_);
    const auto manager = Read<std::uintptr_t>(base + kPlayerManager);
    if (!manager) return false;
    void* world = reinterpret_cast<void* (*)(void*, void*)>(base_ + kPlayerResolver)(
        reinterpret_cast<void*>(manager), nullptr);
    if (!world) return false;
    void* car = nullptr;
    bool valid = false;
    __try {
        reinterpret_cast<void (*)(void*, void**)>(base_ + kPlayerGetter)(world, &car);
        const auto address = reinterpret_cast<std::uintptr_t>(car);
        if (car && Read<std::uintptr_t>(address) == base + 0x2C5CB80) {
            const auto physics = Read<std::uintptr_t>(address + 0x4C08);
            if (physics && Read<std::uintptr_t>(physics) == base + 0x2EB5E18) {
                sample->car = address;
                sample->speed = Read<float>(physics + 0xE28);
                sample->throttle = Read<float>(physics + 0xDB4);
                sample->brake = Read<float>(physics + 0xDFC);
                sample->steer = Read<float>(physics + 0xE00);
                valid = true;
            } else {
                gateReason_ = "unsupported or unavailable player physics";
                Fail("player physics does not match the supported telemetry layout");
            }
        } else if (car) {
            gateReason_ = "unsupported player car type";
            Fail("player lookup returned an unsupported car type");
        }
    } __finally {
        if (car) {
            auto** table = *reinterpret_cast<void***>(car);
            reinterpret_cast<void (*)(void*)>(table[3])(car);
        }
    }
    return valid;
}

bool NativeCamera::ReadPlayerSample(Sample* sample) {
    *sample = {};
    gateReason_ = "player telemetry unavailable";
    __try {
        sample->valid = ReadPlayerSampleUnsafe(sample);
        sample->capturedAt = GetTickCount64();
        return sample->valid;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gateFaulted_ = true;
        gateReason_ = "player telemetry fault; backend disabled";
        return Fail("native player telemetry read/release fault");
    }
}

bool NativeCamera::FreeRoamUnsafe(std::uintptr_t car, int* context) {
    const auto base = reinterpret_cast<std::uintptr_t>(base_);
    const auto manager = Read<std::uintptr_t>(base + kPlayerManager);
    const auto simulation = manager ? Read<std::uintptr_t>(manager + 0x48) : 0;
    if (!simulation) { gateReason_ = "no simulation"; return false; }
    if (Read<unsigned char>(simulation + 0x28)) {
        gateReason_ = "simulation paused";
        return false;
    }
    const auto holder = Read<std::uintptr_t>(base + kContextHolder);
    if (!holder || !car || Read<std::uintptr_t>(car) != base + 0x2C5CB80) {
        gateReason_ = "player car or event context unavailable";
        return false;
    }
    if (Read<int>(car + 0x4D30) != 1) {
        gateReason_ = "driver mode is not player";
        return false;
    }
    NativeShared shared;
    bool allowed = false;
    __try {
        reinterpret_cast<void* (*)(void*, NativeShared*)>(base_ + kContextGetter)(
            reinterpret_cast<void*>(holder), &shared);
        if (shared.object) {
            *context = Read<int>(reinterpret_cast<std::uintptr_t>(shared.object) + 0x60);
            allowed = *context == 2;
        }
    } __finally {
        ReleaseNativeShared(&shared);
    }
    gateReason_ = allowed ? "freeroam" : "event context is not freeroam";
    return allowed;
}

bool NativeCamera::FreeRoam(std::uintptr_t car, int* context) {
    *context = -1;
    __try {
        return FreeRoamUnsafe(car, context);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gateFaulted_ = true;
        gateReason_ = "native context fault; backend disabled";
        return Fail("native freeroam context read/release fault");
    }
}

bool NativeCamera::SameLease(const Snapshot& snapshot) const {
    return haveSaved_ && snapshot.view == saved_.view && snapshot.director == saved_.director &&
        snapshot.relative == saved_.relative && snapshot.group == kRelativeGroup &&
        snapshot.active == snapshot.relative &&
        snapshot.selection == static_cast<double>(saved_.orbitIndex);
}

bool NativeCamera::Owns() {
    __try {
        if (garageMode_) {
            const bool owns = garage_.Owns();
            if (!owns) error_ = garage_.Error();
            return owns;
        }
        return LeaseCurrentUnsafe();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return Fail("native camera ownership read fault");
    }
}

bool NativeCamera::LeaseCurrentUnsafe() {
    if (!haveSaved_) return false;
    const auto base = reinterpret_cast<std::uintptr_t>(base_);
    const auto view = PrimaryViewUnsafe();
    if (!view || view != saved_.view) return false;
    const auto table = Read<std::uintptr_t>(view);
    if (table != base + kViewVtableA && table != base + kViewVtableB) return false;
    const auto director = Read<std::uintptr_t>(view + 0xC0);
    if (director != saved_.director || Read<std::uintptr_t>(director) != base + kDirectorVtable ||
        Group(director) != kRelativeGroup ||
        Read<std::uintptr_t>(director + 0x2F0) != saved_.relative ||
        Read<std::uintptr_t>(director + 0x208) != saved_.relative)
        return false;
    return Read<std::uintptr_t>(saved_.relative) == base + kRelativeVtable &&
        Read<double>(saved_.relative + 0x748) == static_cast<double>(saved_.orbitIndex);
}

bool NativeCamera::StartUnsafe() {
    label_ = kOrbitLabel;
    startCameraGroup_ = -1;
    startCameraTable_ = 0;
    Snapshot snapshot;
    if (!CaptureUnsafe(&snapshot)) return false;
    startCameraGroup_ = snapshot.group;
    startCameraTable_ = snapshot.active ? Read<std::uintptr_t>(snapshot.active) : 0;
    if (!SupportedDrivingCamera(snapshot.group, startCameraTable_, reinterpret_cast<std::uintptr_t>(base_)))
        return Fail("unsupported driving camera group or type; not taking ownership");
    saved_ = snapshot;
    if (garageMode_) {
        const bool started = garage_.Start();
        if (!started && garage_.HasLease()) garage_.Stop();
        haveSaved_ = garage_.HasLease();
        error_ = started ? "none" : garage_.Error();
        return started;
    }
    haveSaved_ = true;
    if (SelectUnsafe(label_)) {
        error_ = "none";
        return true;
    }
    const auto restored = StopUnsafe();
    if (restored == RestoreResult::Failed)
        return Fail("orbit activation failed AND rollback failed; use the game's change-camera control");
    return Fail("native orbit selection did not take; no camera lease retained");
}

bool NativeCamera::SelectUnsafe(unsigned char label) {
    label_ = label;
    Snapshot before;
    if (!CaptureUnsafe(&before)) return false;
    reinterpret_cast<void (*)(void*, unsigned char)>(base_ + kSelectShot)(
        reinterpret_cast<void*>(saved_.director), label);
    Snapshot after;
    if (!CaptureUnsafe(&after)) return false;
    if (after.view != saved_.view || after.director != saved_.director ||
        after.relative != saved_.relative || after.group != kRelativeGroup ||
        after.active != after.relative)
        return Fail("native shot selection changed camera identity");
    const auto data = Read<std::uintptr_t>(after.relative + 0x188);
    const auto entry = Read<std::uintptr_t>(data + 8) +
        static_cast<std::size_t>(after.selection) * kShotSize;
    if (Read<unsigned char>(entry + 0x20) != label || Read<unsigned>(entry + 0x24) != 0)
        return Fail("native shot selector chose an unexpected animation");
    saved_.orbitIndex = static_cast<std::size_t>(after.selection);
    selectedAt_ = GetTickCount64();
    return SameLease(after);
}

bool NativeCamera::UpdateUnsafe() {
    if (!LeaseCurrentUnsafe()) return Fail("camera ownership changed during playback");
    const auto base = reinterpret_cast<std::uintptr_t>(base_);
    const auto relative = saved_.relative;
    const auto data = Read<std::uintptr_t>(relative + 0x188);
    if (!data) return Fail("animation shot table disappeared");
    const auto entries = Read<std::uintptr_t>(data + 8);
    std::size_t count = 0;
    if (!TableCount(entries, Read<std::uintptr_t>(data + 0x10), kShotSize, 512, &count) ||
        saved_.orbitIndex >= count)
        return Fail("animation shot table changed");
    const auto entry = entries + saved_.orbitIndex * kShotSize;
    const auto player = relative + 0x190;
    if (Read<std::uintptr_t>(player) != base + kAnimationVtable ||
        Read<unsigned>(entry + 0x24) != 0)
        return Fail("unsupported native animation player");
    if (Read<unsigned>(relative + 0x740) != saved_.orbitIndex ||
        Read<std::uintptr_t>(player + 0x188) != entry + 0x80) {
        const auto now = GetTickCount64();
        // Selection is immediate; the animation player binds on its next native update.
        if (now >= selectedAt_ && now - selectedAt_ <= kMaxGapMs) return true;
        return Fail("native animation player does not match the owned shot");
    }
    const auto first = Read<std::uintptr_t>(player + 0x190);
    const auto end = Read<std::uintptr_t>(player + 0x198);
    std::size_t keys = 0;
    if (!TableCount(first, end, 64, 4096, &keys) || keys < 2)
        return Fail("invalid native animation key range");
    const float start = Read<float>(first);
    const float finish = Read<float>(end - 64);
    const float elapsed = Read<float>(player + 0x288);
    if (!std::isfinite(start) || !std::isfinite(finish) || !std::isfinite(elapsed) ||
        start < 0 || finish <= start || finish > 600 || elapsed < start || elapsed > finish + 1)
        return Fail("invalid native animation timing");
    if (elapsed < finish - 0.001f) return true;
    return SelectUnsafe(label_ == 17 ? 19 : 17);
}

bool NativeCamera::Update() {
    __try {
        if (garageMode_) {
            const bool updated = garage_.Update();
            if (!updated) error_ = garage_.Error();
            return updated;
        }
        return UpdateUnsafe();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return Fail("native animation playback fault");
    }
}

bool NativeCamera::Start() {
    if (haveSaved_) return Fail("previous camera lease has not been released");
    __try {
        return StartUnsafe();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        // Retain a possibly acquired lease for the transition hooks to retry restoration.
        return Fail("native orbit activation fault; restoration may still be required");
    }
}

RestoreResult NativeCamera::StopUnsafe() {
    if (!haveSaved_) return RestoreResult::Released;
    if (garageMode_) {
        garageRestoreGroup_ = -1;
        garageRestoreCameraTable_ = 0;
        if (!garage_.Stop()) {
            error_ = garage_.Error();
            return RestoreResult::Failed;
        }
        const auto base = reinterpret_cast<std::uintptr_t>(base_);
        const auto view = PrimaryViewUnsafe();
        bool sameDirector = false;
        std::uintptr_t active = 0;
        int group = -1;
        if (view && view == saved_.view) {
            const auto table = Read<std::uintptr_t>(view);
            sameDirector = (table == base + kViewVtableA || table == base + kViewVtableB) &&
                Read<std::uintptr_t>(view + 0xC0) == saved_.director &&
                Read<std::uintptr_t>(saved_.director) == base + kDirectorVtable;
            if (sameDirector) {
                active = Read<std::uintptr_t>(saved_.director + 0x208);
                group = Group(saved_.director);
            }
        }
        garageRestoreGroup_ = group;
        garageRestoreCameraTable_ = active ? Read<std::uintptr_t>(active) : 0;
        const auto action = ClassifyGarageRestore(garage_.StopReleased(), sameDirector,
            active == saved_.active && group == saved_.group,
            garageRestoreCameraTable_ == base + kCinematicCameraVtable);
        if (action == GarageRestore::AlreadyRestored) {
            haveSaved_ = false;
            return RestoreResult::Restored;
        }
        if (action == GarageRestore::Released) {
            haveSaved_ = false;
            return RestoreResult::Released;
        }
        const auto groups = Read<std::uintptr_t>(saved_.director + 0x188);
        std::size_t count = 0;
        if (!TableCount(groups, Read<std::uintptr_t>(saved_.director + 0x190), 64, 32, &count) ||
            saved_.group < 0 || static_cast<std::size_t>(saved_.group) >= count ||
            Read<std::uintptr_t>(groups + static_cast<std::size_t>(saved_.group) * 64 + 0x30) != saved_.active) {
            Fail("saved driving camera is no longer available after garage stop");
            return RestoreResult::Failed;
        }
        reinterpret_cast<void (*)(void*, int)>(base_ + kSetGroup)(
            reinterpret_cast<void*>(saved_.director), saved_.group);
        Snapshot after;
        if (!CaptureUnsafe(&after) || after.view != saved_.view ||
            after.director != saved_.director || after.group != saved_.group ||
            after.active != saved_.active) {
            Fail("driving camera did not resume after garage stop");
            return RestoreResult::Failed;
        }
        haveSaved_ = false;
        return RestoreResult::Restored;
    }
    if (!LeaseCurrentUnsafe()) {
        haveSaved_ = false;
        return RestoreResult::Released;
    }
    const auto groups = Read<std::uintptr_t>(saved_.director + 0x188);
    const auto end = Read<std::uintptr_t>(saved_.director + 0x190);
    std::size_t count = 0;
    if (!TableCount(groups, end, 64, 32, &count) || saved_.group < 0 ||
        static_cast<std::size_t>(saved_.group) >= count ||
        Read<std::uintptr_t>(groups + static_cast<std::size_t>(saved_.group) * 64 + 0x30) != saved_.active) {
        Fail("previous driving-camera group is no longer available");
        return RestoreResult::Failed;
    }
    reinterpret_cast<void (*)(void*, int)>(base_ + kSetGroup)(
        reinterpret_cast<void*>(saved_.director), saved_.group);
    Snapshot after;
    if (!CaptureUnsafe(&after) || after.view != saved_.view ||
        after.director != saved_.director || after.group != saved_.group ||
        after.active != saved_.active) {
        Fail("native driving-camera restoration did not take");
        return RestoreResult::Failed;
    }
    *reinterpret_cast<double*>(saved_.relative + 0x748) = saved_.selection;
    haveSaved_ = false;
    return RestoreResult::Restored;
}

RestoreResult NativeCamera::Stop() {
    __try {
        return StopUnsafe();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        Fail("native camera restoration fault; use the game's change-camera control");
        return RestoreResult::Failed;
    }
}

} // namespace idle_camera
