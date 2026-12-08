#include "OrbitSession.h"
#include "GaragePlayback.h"
#include "GarageRestore.h"
#include "GarageRebind.h"
#include "DrivingCamera.h"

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

struct Backend {
    bool startSucceeds = true;
    bool lease = false;
    bool owns = true;
    bool restoreFails = false;
    bool partialStart = false;
    bool playbackFails = false;
    int starts = 0;
    int restores = 0;
    int writes = 0;
    int updates = 0;

    bool Start() { ++starts; lease = startSucceeds || partialStart; return startSucceeds; }
    bool HasLease() const { return lease; }
    bool Owns() const { return owns; }
    bool Update() { ++updates; return !playbackFails; }
    RestoreResult Stop() {
        ++restores;
        if (restoreFails) return RestoreResult::Failed;
        lease = false;
        if (!owns) return RestoreResult::Released;
        ++writes;
        return RestoreResult::Restored;
    }
};

void OptInAndContinuousPlayback() {
    OrbitSession session;
    Backend backend;
    Check(session.Tick(20000, false, true, 1, backend) == OrbitEvent::None && backend.starts == 0,
          "diagnostic default never starts a camera");
    Check(session.Tick(20000, true, false, 1, backend) == OrbitEvent::None,
          "opt-in alone is insufficient without idle readiness");
    Check(session.Tick(20000, true, true, 0, backend) == OrbitEvent::None,
          "missing car cannot start a camera");
    Check(session.Tick(20000, true, true, 1, backend) == OrbitEvent::Started,
          "opt-in and readiness start one shot");
    Check(session.Tick(27999, true, true, 1, backend) == OrbitEvent::None,
          "playback remains active before 8 seconds");
    Check(session.Tick(28000, true, true, 1, backend) == OrbitEvent::None && session.Active(),
          "no automatic return at 8 seconds");
    Check(session.Tick(3600000, true, true, 1, backend) == OrbitEvent::None &&
          session.Active() && backend.starts == 1 && backend.updates == 3 && backend.restores == 0,
          "continuous playback delegates animation updates without restarting or timing out");
    Check(session.Tick(3600010, false, true, 1, backend) == OrbitEvent::Restored,
          "eligibility loss still restores after long playback");
    Check(session.Tick(3600020, true, true, 1, backend) == OrbitEvent::None && backend.starts == 1,
          "a transient native gate block cannot rearm a consumed idle period");
    session.Tick(3600100, true, false, 1, backend);
    Check(session.Tick(3620100, true, true, 1, backend) == OrbitEvent::Started,
          "a new idle period permits a new cinematic");
}

void CancellationAndTakeover() {
    for (int reason = 0; reason < 4; ++reason) {
        OrbitSession session;
        Backend backend;
        session.Tick(20000, true, true, 1, backend);
        const auto event = session.Tick(reason == 3 ? 100 : 20100, reason != 0,
                                         reason != 1, reason == 2 ? 2 : 1, backend);
        Check(event == OrbitEvent::Restored && backend.writes == 1,
              "disable, activity, car swap, and clock discontinuity restore");
    }
    OrbitSession session;
    Backend backend;
    session.Tick(20000, true, true, 1, backend);
    backend.owns = false;
    Check(session.Tick(20100, true, true, 1, backend) == OrbitEvent::Released && backend.writes == 0,
          "camera takeover must not overwrite the new owner's mode");
    Check(session.Tick(20200, true, true, 1, backend) == OrbitEvent::None,
          "takeover does not cause immediate reacquisition");
}

void FailuresAndTransitionCancellation() {
    OrbitSession session;
    Backend backend;
    backend.startSucceeds = false;
    Check(session.Tick(20000, true, true, 1, backend) == OrbitEvent::StartFailed,
          "failed activation is explicit");
    session.Tick(20100, true, true, 1, backend);
    Check(backend.starts == 1, "failed activation is not retried every frame");
    session.Tick(20200, true, false, 1, backend);
    backend.startSucceeds = true;
    session.Tick(40200, true, true, 1, backend);
    backend.restoreFails = true;
    Check(session.Cancel(backend) == OrbitEvent::RestoreFailed && session.Active() && session.Faulted(),
          "restore failure retains the lease and faults rather than claiming success");
    const int attempts = backend.restores;
    session.Tick(40300, false, false, 1, backend);
    Check(backend.restores == attempts, "faulted restore does not spin native calls every frame");
    backend.restoreFails = false;
    Check(session.Cancel(backend) == OrbitEvent::Restored && !session.Faulted(),
          "an explicit transition stop can retry restoration");
    Check(session.Tick(40400, true, true, 1, backend) == OrbitEvent::None,
          "stale readiness after a transition cannot reactivate the camera");

    OrbitSession partial;
    Backend failed;
    failed.startSucceeds = false;
    failed.partialStart = true;
    Check(partial.Tick(20000, true, true, 1, failed) == OrbitEvent::StartFailed &&
          partial.Active() && partial.Faulted(),
          "partial activation retains a possible lease for emergency restoration");
    Check(partial.Cancel(failed) == OrbitEvent::Restored,
          "transition cancellation recovers a partial activation");

    OrbitSession playback;
    Backend animation;
    playback.Tick(20000, true, true, 1, animation);
    animation.playbackFails = true;
    Check(playback.Tick(20100, true, true, 1, animation) == OrbitEvent::PlaybackFailed &&
          !playback.Active() && animation.writes == 1,
          "animation failure restores and surfaces the failed playback");
    playback.Tick(20200, true, true, 1, animation);
    Check(animation.starts == 1, "failed playback cannot restart in the same idle period");

    OrbitSession unrecoverable;
    Backend broken;
    unrecoverable.Tick(20000, true, true, 1, broken);
    broken.playbackFails = true;
    broken.restoreFails = true;
    Check(unrecoverable.Tick(20100, true, true, 1, broken) == OrbitEvent::RestoreFailed &&
          unrecoverable.Active() && unrecoverable.Faulted(),
          "animation plus restoration failure retains a faulted lease");
}

void GarageTimelinePolicy() {
    Check(ClassifyGaragePlayback(71.2f, 0, 0, 0) == GaragePlayback::Stopped,
          "a loaded but unstarted garage scene is not playing");
    Check(ClassifyGaragePlayback(71.2f, 0, 1, 0) == GaragePlayback::Playing &&
          ClassifyGaragePlayback(71.2f, 71.2f, 1, 0) == GaragePlayback::Playing,
          "native playback includes the last timeline instant");
    Check(ClassifyGaragePlayback(71.2f, 71.21f, 1, 0) == GaragePlayback::Ended &&
          ClassifyGaragePlayback(71.2f, 71.2f, 0, 0) == GaragePlayback::Ended,
          "both overshooting and stopped endings permit looping");
    Check(ClassifyGaragePlayback(71.2f, 10, 0, 0) == GaragePlayback::Stopped &&
          ClassifyGaragePlayback(71.2f, 10, 0, 1) == GaragePlayback::Stopped,
          "external stop or pause does not silently restart playback");
    Check(ClassifyGaragePlayback(71.2f, -1, 1, 0) == GaragePlayback::Invalid &&
          ClassifyGaragePlayback(71.2f, 73, 1, 0) == GaragePlayback::Invalid &&
          ClassifyGaragePlayback(71.2f, 10, 2, 0) == GaragePlayback::Invalid &&
          ClassifyGaragePlayback(10, 0, 1, 0) == GaragePlayback::Invalid &&
          ClassifyGaragePlayback(71.2f, std::numeric_limits<float>::quiet_NaN(), 1, 0) ==
              GaragePlayback::Invalid,
          "unexpected scene timing and playback state are rejected");
}

void GarageRestorationPolicy() {
    Check(ClassifyGarageRestore(false, true, false, true) == GarageRestore::RestoreDriving,
          "stopping an owned cinematic explicitly reselects the previous driving camera");
    Check(ClassifyGarageRestore(false, true, true, false) == GarageRestore::AlreadyRestored,
          "an already restored driving camera is not changed again");
    Check(ClassifyGarageRestore(false, true, false, false) == GarageRestore::Released &&
          ClassifyGarageRestore(true, true, false, true) == GarageRestore::Released &&
          ClassifyGarageRestore(false, false, false, true) == GarageRestore::Released,
          "other camera modes, scene replacement and view replacement are left untouched");
}

void DrivingCameraPolicy() {
    constexpr std::uintptr_t base = 0x140000000;
    Check(SupportedDrivingCamera(0, 0, base) && SupportedDrivingCamera(1, 0, base),
          "previously supported chase groups remain supported");
    Check(SupportedDrivingCamera(2, base + 0x2E78120, base) &&
          SupportedDrivingCamera(3, base + 0x2E77EA8, base) &&
          SupportedDrivingCamera(4, base + 0x2E703B0, base),
          "driver, hood and bumper camera types are supported");
    Check(!SupportedDrivingCamera(2, base + 0x2E77EA8, base) &&
          !SupportedDrivingCamera(3, 0, base) &&
          !SupportedDrivingCamera(4, base + 0x2E78120, base),
          "new driving groups reject missing or mismatched native camera types");
    Check(!SupportedDrivingCamera(-1, base + 0x2E78120, base) &&
          !SupportedDrivingCamera(5, base + 0x2E78120, base) &&
          !SupportedDrivingCamera(13, base + 0x2E78120, base),
          "free and cinematic camera groups remain excluded");
}

void GarageRebindPolicy() {
    Check(ClassifyGarageRebind(false, 4, true, true) == GarageRebind::Keep,
          "the current car keeps its prepared scene");
    Check(ClassifyGarageRebind(true, 0, false, false) == GarageRebind::AdoptUnloaded,
          "a car change before loading uses the new car");
    for (int state = 1; state <= 3; ++state)
        Check(ClassifyGarageRebind(true, state, true, false) == GarageRebind::WaitForLoad,
              "in-flight loading completes before a scene is reloaded");
    Check(ClassifyGarageRebind(true, 4, true, true) == GarageRebind::Reload,
          "a stopped owned scene is unloaded for a changed car");
    Check(ClassifyGarageRebind(true, 4, false, true) == GarageRebind::Reject &&
          ClassifyGarageRebind(true, 4, true, false) == GarageRebind::Reject &&
          ClassifyGarageRebind(true, 5, true, true) == GarageRebind::Reject,
          "unowned, playing and invalid scenes cannot be unloaded for rebind");
}

void GaragePreparationPolicy() {
    GaragePreparation preparation;
    Check(!preparation.Begin(false, false), "do not prepare while driving or counting down");
    Check(preparation.Begin(true, false), "first settled idle period requests fresh bindings");
    Check(!preparation.Begin(true, false), "an in-flight load is not restarted each tick");
    Check(!preparation.Begin(true, true), "active playback is not reloaded");
    Check(!preparation.Begin(false, false) && preparation.Begin(true, false),
          "a new idle period refreshes even when the car pointer is reused");
    Check(!preparation.Begin(false, false) && preparation.Begin(true, false),
          "abandoned loading is refreshed on the next idle period");
    preparation.Reset();
    Check(preparation.Begin(true, false), "transitions invalidate the previous preparation");
    Check(ClassifyGarageRebind(true, 4, true, true) == GarageRebind::Reload &&
          ClassifyGarageRebind(true, 2, true, false) == GarageRebind::WaitForLoad,
          "a refresh reloads an owned stopped scene or waits for an in-flight load");
}

} // namespace

int main() {
    OptInAndContinuousPlayback();
    CancellationAndTakeover();
    FailuresAndTransitionCancellation();
    GarageTimelinePolicy();
    GarageRestorationPolicy();
    DrivingCameraPolicy();
    GarageRebindPolicy();
    GaragePreparationPolicy();
    std::cout << "Orbit session: continuous playback, cancellation, ownership and failure cases passed.\n";
}
