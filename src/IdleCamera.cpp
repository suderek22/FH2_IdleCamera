#include "fh2mod.h"
#include "fh2mod_hud.h"
#include "IdleDetector.h"
#include "GarageAssets.h"
#include "GarageRebind.h"
#include "NativeCamera.h"
#include "NativeHud.h"
#include "fh2mod_l10n.h"
#ifdef _MSC_VER
#pragma warning(push)
// The platform generator uses valid three-digit octal escapes followed by digits.
#pragma warning(disable: 4125)
#endif
#include "IdleCamera_l10n.inc"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include <windows.h>
#include <xinput.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <mutex>
#include <string>

namespace {

using namespace idle_camera;

constexpr std::uintptr_t kHudHookRva = 0x783E67;
constexpr unsigned char kHudCode[] = {
    0x48, 0x8B, 0x9F, 0xE0, 0x00, 0x00, 0x00, 0x48,
    0x8B, 0xC8, 0xFF, 0x92, 0xA0, 0x01, 0x00, 0x00
};

const FH2ModApi* api = nullptr;
FH2Mod* mod = nullptr;
std::atomic<bool> enabled{true};
std::atomic<bool> hookReady{false};
std::atomic<bool> nativeReady{false};
std::atomic<bool> nativeFreeroam{false};
std::atomic<bool> garageTransition{false};
std::atomic<std::uint64_t> nativeGateAt{0};
std::atomic<int> eventContext{-1};
std::atomic<bool> orbitActive{false};
std::atomic<bool> orbitFaulted{false};
std::atomic<int> delaySeconds{20};
std::atomic<bool> hideHud{true};
std::atomic<bool> hudHeld{false};
bool garageAssets = false;
bool garageBackend = false;
std::atomic<const char*> garageStage{"not selected"};
const FH2HudInterface* hud = nullptr;
std::atomic<bool> hudFailed{false};
std::atomic<bool> nativeHudReady{false};
std::atomic<bool> nativeHudFallback{false};
std::wstring settingsPath;
std::atomic<const char*> nativeError{"not configured"};
std::atomic<const char*> gateReason{"native lifecycle not seen"};
std::atomic<DWORD> nativeThread{0};
NativeCamera camera;
NativeHud nativeHud;
OrbitSession orbit;
GaragePreparation garagePreparation;
using StateFn = std::uintptr_t (*)(void*);
StateFn originalPoll = nullptr;
StateFn originalPause = nullptr;
StateFn originalEvent = nullptr;
std::mutex sampleMutex;
Sample latestSample;
std::mutex statusMutex;
Result latestResult;
std::uint64_t latestResultAt = 0;
std::uintptr_t latestResultCar = 0;

bool MatchesCode(const unsigned char* code) {
    __try {
        return std::memcmp(code, kHudCode, sizeof kHudCode) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ReadSample(const FH2Context* ctx, Sample* sample) {
    __try {
        if (!ctx->rdi || !ctx->rax) return false;
        const auto* hudObject = reinterpret_cast<const unsigned char*>(ctx->rdi);
        const auto* state = reinterpret_cast<const unsigned char*>(ctx->rax);
        sample->car = *reinterpret_cast<const std::uintptr_t*>(hudObject + 0xE8);
        if (!sample->car) return false;
        sample->speed = *reinterpret_cast<const float*>(state + 0xE28);
        sample->throttle = *reinterpret_cast<const float*>(state + 0xDB4);
        sample->brake = *reinterpret_cast<const float*>(state + 0xDFC);
        sample->steer = *reinterpret_cast<const float*>(state + 0xE00);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void HudHook(FH2Context* ctx, void*) {
    Sample sample;
    sample.valid = ReadSample(ctx, &sample);
    std::lock_guard<std::mutex> lock(sampleMutex);
    sample.capturedAt = GetTickCount64();
    latestSample = sample;
}

bool GameIsForeground() {
    DWORD process = 0;
    const HWND window = GetForegroundWindow();
    return window && GetWindowThreadProcessId(window, &process) &&
        process == GetCurrentProcessId();
}

class InputObserver {
public:
    bool Active() {
        bool active = false;
        for (int key = 1; key < 255; ++key)
            active = (GetAsyncKeyState(key) & 0x8000) != 0 || active;

        POINT cursor{};
        if (!GetCursorPos(&cursor)) {
            if (!cursorFailed_) api->log(mod, "Input error: GetCursorPos failed; countdown blocked.");
            cursorFailed_ = true;
            return true;
        }
        if (cursorFailed_) api->log(mod, "Mouse observation recovered.");
        cursorFailed_ = false;
        active = active || (haveCursor_ && (cursor.x != cursor_.x || cursor.y != cursor_.y));
        cursor_ = cursor;
        haveCursor_ = true;

        for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
            XINPUT_STATE state{};
            const DWORD error = XInputGetState(i, &state);
            if (error != ERROR_SUCCESS && error != ERROR_DEVICE_NOT_CONNECTED) {
                if (!padFailed_[i]) {
                    char line[128];
                    std::snprintf(line, sizeof line, "Input error: XInput slot %lu returned %lu; countdown blocked.",
                                  static_cast<unsigned long>(i), static_cast<unsigned long>(error));
                    api->log(mod, line);
                }
                padFailed_[i] = true;
                active = true;
                continue;
            }
            if (padFailed_[i]) api->log(mod, "Controller observation recovered.");
            padFailed_[i] = false;
            const bool connected = error == ERROR_SUCCESS;
            active = active || connected != connected_[i];
            connected_[i] = connected;
            if (!connected) continue;
            const auto& pad = state.Gamepad;
            active = active || pad.wButtons != 0 ||
                pad.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD ||
                pad.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD ||
                OutsideDeadzone(pad.sThumbLX, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE) ||
                OutsideDeadzone(pad.sThumbLY, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE) ||
                OutsideDeadzone(pad.sThumbRX, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE) ||
                OutsideDeadzone(pad.sThumbRY, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);
        }
        return active;
    }

private:
    static bool OutsideDeadzone(SHORT value, int zone) {
        return value < -zone || value > zone;
    }
    POINT cursor_{};
    bool haveCursor_ = false;
    bool cursorFailed_ = false;
    bool connected_[XUSER_MAX_COUNT]{};
    bool padFailed_[XUSER_MAX_COUNT]{};
};

void OnEnabled(void*, const char*, int value) {
    enabled.store(value != 0);
}

void SaveDelay(int seconds) {
    wchar_t value[16];
    std::swprintf(value, sizeof value / sizeof *value, L"%d", seconds);
    if (!WritePrivateProfileStringW(L"IdleCamera", L"DelaySeconds", value, settingsPath.c_str()))
        api->log(mod, "ERROR: could not save idle delay to IdleCamera.ini; change applies only this session.");
}

void OnDelay(void*, const char*, float value) {
    if (!ValidDelaySeconds(value)) {
        api->log(mod, "ERROR: rejected invalid idle delay; expected 10 through 60 seconds in steps of 5.");
        return;
    }
    const int seconds = static_cast<int>(value);
    delaySeconds.store(seconds);
    SaveDelay(seconds);
}

void OnHideHud(void*, const char*, int value) {
    hideHud.store(value != 0);
}

bool InstallGarageAssets() {
    GarageAssets generated;
    std::string error;
    if (!PrepareGarageAssets(api->game_dir, &generated, &error)) {
        const std::string line = "ERROR: could not prepare garage assets from the installed game: " + error;
        api->log(mod, line.c_str());
        return false;
    }
    struct Asset { const wchar_t* relative; const char* media; const std::string* data; };
    const Asset assets[] = {
        {L"Cinematics\\Global\\IdleCamera\\IdleCameraGarage.xml",
         "Cinematics/Global/IdleCamera/IdleCameraGarage.xml", &generated.cinematic},
        {L"EntityModel\\entities_offline_freeroam.xml",
         "EntityModel/entities_offline_freeroam.xml", &generated.mainland},
        {L"EntityModel\\entities_offline_freeroam_island.xml",
         "EntityModel/entities_offline_freeroam_island.xml", &generated.island}
    };
    const std::wstring roots[] = {
        std::wstring(api->game_dir) + L"\\mediaoverride\\",
        std::wstring(api->game_dir) + L"\\mediapc\\",
        std::wstring(api->azimuth_dir) + L"\\data\\titles\\1A96545B\\tmp\\fh2-platform\\media\\"
    };
    for (const auto& asset : assets) {
        const auto manifest = std::wstring(api->azimuth_dir) + L"\\fh2-mods\\platform-files.txt";
        if (!CompatibleGarageOwner(manifest, asset.media, &error)) {
            const std::string line = std::string("ERROR: garage override conflict for ") +
                asset.media + ": " + error;
            api->log(mod, line.c_str());
            return false;
        }
        for (const auto& root : roots) {
            if (!CompatibleGarageOverride(root + asset.relative, *asset.data, &error)) {
                const std::string line = std::string("ERROR: garage override conflict for ") +
                    asset.media + ": " + error;
                api->log(mod, line.c_str());
                return false;
            }
        }
    }
    for (std::size_t i = 0; i < 3; ++i) {
        if (!api->set_file(mod, assets[i].media, assets[i].data->data(), assets[i].data->size())) {
            for (std::size_t j = 0; j < i; ++j) api->clear_file(mod, assets[j].media);
            api->log(mod, "ERROR: garage override registration failed; own overrides cleared, exact garage disabled.");
            return false;
        }
    }
    api->log(mod, "Exact garage assets registered with dedicated mainland/island camera entities. No stock archive changes.");
    return true;
}

void ReleaseHud() {
    nativeHud.Request(false);
    if (!nativeHud.Held()) nativeHudFallback.store(false);
    if (hudHeld.exchange(false) && !hud->hold_game_hud(mod, 0)) {
        hudFailed = true;
        api->log(mod, "ERROR: HUD release failed; no further lease renewals. Platform expiry is the recovery path.");
    }
}

void UpdateHud() {
    if (!orbit.Active() || orbit.Faulted() || !hideHud.load()) {
        ReleaseHud();
        return;
    }
    if (nativeHudFallback.load()) {
        nativeHud.Request(true);
        return;
    }
    if (hudFailed.load()) return;
    if (!hud) {
        if (nativeHudReady.load()) {
            nativeHudFallback.store(true);
            nativeHud.Request(true);
            api->log(mod, "HUD interface unavailable; using experimental native HUD fallback.");
        }
        return;
    }
    const auto status = hud->hud_status(mod);
    if (!(status & FH2_HUD_AVAILABLE) || (status & FH2_HUD_LAPSED)) {
        const bool mayFallback = !(status & FH2_HUD_AVAILABLE) &&
            !(status & FH2_HUD_LAPSED) && !hudHeld.load() && nativeHudReady.load();
        ReleaseHud();
        if (mayFallback) {
            nativeHudFallback.store(true);
            nativeHud.Request(true);
            api->log(mod, "HUD layer unavailable; using experimental native HUD fallback.");
        } else {
            hudFailed = true;
            api->log(mod, "ERROR: HUD layer unavailable or lease lapsed; camera continues with HUD hiding disabled.");
        }
        return;
    }
    if (!hudHeld.load()) {
        if (hud->hold_game_hud(mod, 1)) hudHeld.store(true);
        else {
            hudFailed = true;
            api->log(mod, "ERROR: game HUD hold refused; camera continues without HUD hiding.");
        }
    }
}

void ReportOrbit(OrbitEvent event) {
    static std::size_t loggedShot = 0;
    static std::uint64_t loggedGarageLoops = 0;
    orbitActive.store(orbit.Active());
    orbitFaulted.store(orbit.Faulted());
    nativeError.store(camera.GarageMode() && camera.GarageFaulted() ?
        camera.GarageError() : camera.Error());
    UpdateHud();
    switch (event) {
    case OrbitEvent::None:
        if (camera.GarageMode() && orbit.Active() && !orbit.Faulted() &&
            camera.GarageLoops() != loggedGarageLoops) {
            char line[128];
            std::snprintf(line, sizeof line, "GARAGE: completed 71.2-second loops=%llu.",
                          static_cast<unsigned long long>(camera.GarageLoops()));
            api->log(mod, line);
            loggedGarageLoops = camera.GarageLoops();
        }
        if (!camera.GarageMode() && orbit.Active() && !orbit.Faulted() &&
            camera.ActiveShotIndex() != loggedShot) {
            char line[160];
            std::snprintf(line, sizeof line, "CINEMATIC: next native replay animation; label=%u index=%llu.",
                          static_cast<unsigned>(camera.ActiveShotLabel()),
                          static_cast<unsigned long long>(camera.ActiveShotIndex()));
            api->log(mod, line);
            loggedShot = camera.ActiveShotIndex();
        }
        return;
    case OrbitEvent::Started:
        loggedShot = camera.ActiveShotIndex();
        loggedGarageLoops = camera.GarageLoops();
        {
            char line[256];
            std::snprintf(line, sizeof line, "CINEMATIC: %s started; saved driving group=%d camera_vtable=0x%llX. Input cancels.",
                          camera.GarageMode() ? "exact 12-shot garage sequence" : "native replay animation loop",
                          camera.StartCameraGroup(),
                          static_cast<unsigned long long>(camera.StartCameraTable()));
            api->log(mod, line);
        }
        return;
    case OrbitEvent::Restored:
        api->log(mod, "CINEMATIC: previous driving camera group restored.");
        return;
    case OrbitEvent::Released:
        if (camera.GarageMode()) {
            char line[224];
            std::snprintf(line, sizeof line,
                          "CINEMATIC: garage camera ownership released; group=%d active_vtable=0x%llX; no unowned camera writes.",
                          camera.GarageRestoreGroup(),
                          static_cast<unsigned long long>(camera.GarageRestoreCameraTable()));
            api->log(mod, line);
        } else {
            api->log(mod, "CINEMATIC: camera ownership changed; left the current camera untouched.");
        }
        return;
    case OrbitEvent::StartFailed:
    case OrbitEvent::PlaybackFailed:
    case OrbitEvent::RestoreFailed:
        char line[256];
        std::snprintf(line, sizeof line, "ERROR: orbit %s: %s%s (start_group=%d camera_vtable=0x%llX)",
                      event == OrbitEvent::StartFailed ? "start failed" :
                      event == OrbitEvent::PlaybackFailed ? "playback failed (camera lease released)" : "restoration failed",
                      camera.Error(), orbit.Faulted() ? "; automatic native operations stopped" : "",
                      camera.StartCameraGroup(), static_cast<unsigned long long>(camera.StartCameraTable()));
        api->log(mod, line);
        return;
    }
}

bool OnNativeThread() {
    const DWORD current = GetCurrentThreadId();
    DWORD expected = 0;
    nativeThread.compare_exchange_strong(expected, current);
    if (nativeThread.load() == current) return true;
    nativeFreeroam.store(false);
    ReleaseHud();
    if (nativeReady.exchange(false))
        api->log(mod, "ERROR: native lifecycle callbacks changed threads; camera test disabled. Use change-camera if needed.");
    return false;
}

bool HudEligible() {
    const auto flags = api->ui_status(mod);
    return GameIsForeground() && HudAllowsIdle((flags & FH2_UI_ON_SCREEN) != 0,
        (flags & FH2_UI_GAME_HUD_HIDDEN) != 0, hudHeld.load() || nativeHud.Held(), orbitActive.load());
}

std::uintptr_t PollHook(void* self) {
    if (nativeReady.load() && OnNativeThread()) {
        Sample sample;
        camera.ReadPlayerSample(&sample);
        {
            std::lock_guard<std::mutex> lock(sampleMutex);
            latestSample = sample;
        }
        const auto now = GetTickCount64();
        int context = -1;
        const bool available = sample.valid && sample.car && sample.capturedAt <= now &&
            now - sample.capturedAt <= kMaxGapMs;
        const bool roam = available && camera.FreeRoam(sample.car, &context);
        gateReason.store(!available && sample.valid ? "native telemetry stale" : camera.GateReason());
        nativeError.store(camera.Error());
        eventContext.store(context);
        nativeFreeroam.store(roam);
        nativeGateAt.store(now);
        if (camera.GateFaulted()) {
            ReportOrbit(orbit.Cancel(camera));
            nativeReady.store(false);
            api->log(mod, "ERROR: native telemetry/context gate faulted; camera backend disabled for this session.");
            return originalPoll(self);
        }
        Result result;
        std::uint64_t resultAt;
        std::uintptr_t resultCar;
        {
            std::lock_guard<std::mutex> lock(statusMutex);
            result = latestResult;
            resultAt = latestResultAt;
            resultCar = latestResultCar;
        }
        const auto decisionNow = GetTickCount64();
        const bool freshDecision = resultAt <= decisionNow && decisionNow - resultAt <= 100;
        const bool ready = result.state == State::Ready && resultCar == sample.car &&
            ClassifySample(decisionNow, sample, false) == State::Waiting;
        const bool eligible = enabled.load() && roam && freshDecision && HudEligible();
        if (garageTransition.exchange(false)) garagePreparation.Reset();
        if (garagePreparation.Begin(eligible && ready, orbit.Active()))
            camera.RefreshGarage();
        bool sceneReady = !camera.GarageMode() || orbit.Active();
        if (camera.GarageMode() && !orbit.Active() && eligible && ready) {
            sceneReady = garageAssets && garageBackend && camera.PrepareGarage(sample.car);
            const char* stage = garageAssets && garageBackend ? camera.GarageStage() : "assets/backend unavailable";
            if (garageStage.exchange(stage) != stage) {
                char line[256];
                std::snprintf(line, sizeof line, "GARAGE: %s; state=%d duration=%.3f; %s.", stage,
                              camera.GarageLoadState(), static_cast<double>(camera.GarageDuration()),
                              camera.GarageFaulted() ? camera.GarageError() : "native scene preparation");
                api->log(mod, line);
            }
        }
        Result latest;
        std::uint64_t latestAt;
        std::uintptr_t latestCar;
        {
            std::lock_guard<std::mutex> lock(statusMutex);
            latest = latestResult;
            latestAt = latestResultAt;
            latestCar = latestResultCar;
        }
        const auto finalNow = GetTickCount64();
        const bool finalReady = latest.state == State::Ready && latestCar == sample.car &&
            ClassifySample(finalNow, sample, false) == State::Waiting;
        const bool finalEligible = eligible && latestAt <= finalNow && finalNow - latestAt <= 100 &&
            HudEligible();
        garagePreparation.Begin(finalEligible && finalReady, true);
        ReportOrbit(orbit.Tick(finalNow, finalEligible && sceneReady, finalReady, sample.car, camera));
    }
    return originalPoll(self);
}

void BeforeTransition() {
    nativeFreeroam.store(false);
    garageTransition.store(true);
    ReleaseHud();
    if (nativeReady.load() && orbitActive.load() && OnNativeThread())
        ReportOrbit(orbit.Cancel(camera));
}

std::uintptr_t PauseHook(void* self) {
    BeforeTransition();
    return originalPause(self);
}

std::uintptr_t EventHook(void* self) {
    BeforeTransition();
    return originalEvent(self);
}

void InstallNativeHooks(unsigned char* base) {
    if (!camera.Configure(base)) {
        nativeError.store(camera.Error());
        char line[256];
        std::snprintf(line, sizeof line, "ERROR: native orbit backend disabled: %s. Diagnostic observer remains available.",
                      camera.Error());
        api->log(mod, line);
        return;
    }
    if (garageAssets) {
        garageBackend = camera.ConfigureGarage(base);
        if (!garageBackend) {
            char line[256];
            std::snprintf(line, sizeof line, "ERROR: exact garage backend unavailable: %s.", camera.GarageError());
            api->log(mod, line);
        }
        nativeHudReady.store(nativeHud.Install(api, mod, base));
    }
    // The platform owns chaining: these entries may already be hooked by ANNA/TrackLoader.
    FH2Hook* hooks[] = {
        api->hook_function(mod, "IdleCamera: native lifecycle tick", base + 0x964810,
                           reinterpret_cast<void*>(PollHook), reinterpret_cast<void**>(&originalPoll)),
        api->hook_function(mod, "IdleCamera: restore before pause", base + 0x8E98E0,
                           reinterpret_cast<void*>(PauseHook), reinterpret_cast<void**>(&originalPause)),
        api->hook_function(mod, "IdleCamera: restore before event", base + 0x912860,
                           reinterpret_cast<void*>(EventHook), reinterpret_cast<void**>(&originalEvent))
    };
    bool ok = true;
    for (auto* hook : hooks) {
        if (!hook || !api->enable_hooks(mod, hook)) {
            ok = false;
            break;
        }
    }
    if (!ok) {
        for (auto* hook : hooks)
            if (hook && !api->disable_hooks(mod, hook))
                api->log(mod, "ERROR: could not disable an incomplete native lifecycle hook.");
        nativeError.store("native lifecycle hooks unavailable");
        api->log(mod, "ERROR: native lifecycle hooks incomplete; orbit test unavailable.");
        return;
    }
    nativeError.store("none");
    nativeReady.store(true);
    api->log(mod, "Native cinematic backend ready. Freeroam gate requires context 2, unpaused simulation and player driving.");
}

void Status(void*, const char*, const char* args, char* reply, std::size_t size) {
    if (args && *args) {
        std::snprintf(reply, size, "error: idlecamera_status takes no arguments");
        return;
    }
    std::lock_guard<std::mutex> lock(statusMutex);
    std::snprintf(reply, size,
                  "version=0.5.3 mode=exact-garage garage=\"%s\" hook=%s enabled=%d native_ready=%d freeroam=%d context=%d gate=\"%s\" orbit_active=%d orbit_faulted=%d state=\"%s\" elapsed_ms=%llu delay_ms=%llu hud_hold=%d hud_supported=%d hud_failed=%d native_hud_ready=%d native_hud_fallback=%d native_hud_hold=%d native_hud_failed=%d native_error=\"%s\"",
                  garageStage.load(),
                  hookReady.load() ? "ready" : "unavailable", enabled.load() ? 1 : 0,
                  nativeReady.load() ? 1 : 0, nativeFreeroam.load() ? 1 : 0, eventContext.load(),
                  gateReason.load(),
                  orbitActive.load() ? 1 : 0, orbitFaulted.load() ? 1 : 0,
                  StateName(latestResult.state),
                  static_cast<unsigned long long>(latestResult.elapsedMs),
                  static_cast<unsigned long long>(delaySeconds.load()) * 1000,
                  hudHeld.load() ? 1 : 0, hud ? 1 : 0, hudFailed.load() ? 1 : 0,
                  nativeHudReady.load() ? 1 : 0, nativeHudFallback.load() ? 1 : 0,
                  nativeHud.Held() ? 1 : 0, nativeHud.Failed() ? 1 : 0, nativeError.load());
}

DWORD WINAPI Observe(void*) {
    auto* base = static_cast<unsigned char*>(api->wait_for_code(60000));
    if (!base) {
        api->log(mod, "ERROR: timed out waiting for game code. Restart the game to retry.");
        return 1;
    }
    if (!MatchesCode(base + kHudHookRva)) {
        api->log(mod, "ERROR: unsupported or modified HUD code at RVA 0x783E67; no hook installed.");
        return 1;
    }
    FH2Hook* hook = api->hook_instruction(mod, "IdleCamera: diagnostic HUD telemetry",
                                         base + kHudHookRva, HudHook, nullptr);
    if (!hook || !api->enable_hooks(mod, hook)) {
        api->log(mod, "ERROR: could not enable HUD telemetry hook; observer stopped.");
        return 1;
    }
    hookReady.store(true);
    InstallNativeHooks(base);
    api->log(mod, "Observer ready. The garage cinematic is enabled by default.");
    IdleDetector detector;
    InputObserver input;
    State previous = State::Unavailable;
    const char* previousGate = nullptr;
    for (;;) {
        Sample sample;
        {
            std::lock_guard<std::mutex> lock(sampleMutex);
            sample = latestSample;
        }
        const bool roam = nativeFreeroam.load();
        const auto gateAt = nativeGateAt.load();
        const auto gateNow = GetTickCount64();
        const bool nativeEligible = roam && gateAt <= gateNow &&
            gateNow - gateAt <= kMaxGapMs;
        const bool eligible = HudEligible() && (!nativeReady.load() || nativeEligible);
        const bool observe = enabled.load();
        const bool activity = observe && eligible && input.Active();
        const auto observedAt = GetTickCount64();
        if (!detector.SetDelaySeconds(static_cast<float>(delaySeconds.load()))) {
            enabled.store(false);
            api->log(mod, "ERROR: invalid runtime idle delay; observation disabled.");
            return 1;
        }
        const auto result = detector.Update(observedAt, sample, observe, eligible, activity);
        {
            std::lock_guard<std::mutex> lock(statusMutex);
            latestResult = result;
            latestResultAt = observedAt;
            latestResultCar = sample.car;
        }
        const char* gate = gateReason.load();
        if (result.state != previous || (result.state == State::Ineligible && gate != previousGate)) {
            char line[256];
            std::snprintf(line, sizeof line, "Detector: %s; elapsed=%llu ms; context=%d; gate=%s; enabled=%s.",
                          StateName(result.state), static_cast<unsigned long long>(result.elapsedMs),
                          eventContext.load(), gate, enabled.load() ? "yes" : "no");
            api->log(mod, line);
            previous = result.state;
        }
        previousGate = gate;
        Sleep(16);
    }
}

} // namespace

FH2MOD_EXPORT int fh2mod_init(const FH2ModApi* platform) {
    if (!platform || platform->api_version < 10 ||
        platform->size < offsetof(FH2ModApi, ui_uses) + sizeof(platform->ui_uses) ||
        !platform->register_mod || !platform->log || !platform->wait_for_code ||
        !platform->hook_instruction || !platform->hook_function || !platform->disable_hooks ||
        !platform->enable_hooks || !platform->ui_status || !platform->ui_uses ||
        !platform->add_setting || !platform->add_command || !platform->get_interface ||
        !platform->azimuth_dir || !*platform->azimuth_dir || !platform->game_dir ||
        !platform->set_file || !platform->clear_file)
        return 1;

    api = platform;
    FH2ModInfo info{};
    info.size = sizeof info;
    info.name = "IdleCamera";
    info.version = "0.5.3";
    info.github_repo = "suderek22/FH2_IdleCamera";
    info.check_updates = 1;
    info.platform_version = "2.9.0";
    info.description = FH2_TR_DESCRIPTION("Idle freeroam cinematics with a configurable delay, HUD hiding and original garage shots.");
    info.offline_only = 0;
    mod = api->register_mod(&info);
    if (!mod) return 1;
    // ui_status tracks the driving HUD only when the pop-up/tip service is requested.
    if (!api->ui_uses(mod, FH2_UI_USES_TIPS)) {
        api->log(mod, "ERROR: could not request HUD visibility tracking; observer not started.");
        return 1;
    }
    if (FH2_ADD_TRANSLATIONS(api, mod, idlecamera_translations) !=
        static_cast<int>(sizeof idlecamera_translations / sizeof *idlecamera_translations))
        api->log(mod, "ERROR: some menu translations were not loaded; platform English fallback will be used.");

    settingsPath = std::wstring(api->azimuth_dir) + L"\\fh2-mods\\IdleCamera.ini";
    const DWORD attributes = GetFileAttributesW(settingsPath.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES) {
        wchar_t value[64];
        GetPrivateProfileStringW(L"IdleCamera", L"DelaySeconds", L"20", value,
                                 static_cast<DWORD>(sizeof value / sizeof *value), settingsPath.c_str());
        wchar_t* end = nullptr;
        const long seconds = std::wcstol(value, &end, 10);
        if (end != value && !*end && seconds >= kMinDelaySeconds && seconds <= kMaxDelaySeconds &&
            ValidDelaySeconds(static_cast<float>(seconds)))
            delaySeconds.store(static_cast<int>(seconds));
        else
            api->log(mod, "ERROR: invalid DelaySeconds in IdleCamera.ini; using the 20-second default.");
    } else if (GetLastError() != ERROR_FILE_NOT_FOUND) {
        api->log(mod, "ERROR: cannot inspect IdleCamera.ini; using the 20-second default.");
    }

    hud = static_cast<const FH2HudInterface*>(api->get_interface(FH2_HUD_INTERFACE, FH2_HUD_INTERFACE_VERSION));
    if (hud && (hud->size < offsetof(FH2HudInterface, hold_game_hud) + sizeof hud->hold_game_hud ||
                !hud->add_hud_layer || !hud->hud_status || !hud->hold_game_hud))
        hud = nullptr;
    if (hud) {
        FH2HudLayer layer{};
        layer.size = sizeof layer;
        layer.parts = FH2_HUD_PART_CHIPS;
        layer.lease_ms = 1000;
        if (!hud->add_hud_layer(mod, &layer)) hud = nullptr;
    }
    if (!hud) api->log(mod, "HUD hold interface unavailable; native fallback will be checked when game code is ready.");

    FH2Setting setting{};
    setting.size = sizeof setting;
    setting.key = "Enabled";
    setting.label = FH2_TR(api, mod, "row.Enabled.label", "Enable idle camera");
    setting.description = FH2_TR(api, mod, "row.Enabled.description", "Play the garage cinematic when idle. Turning this off cancels it. Resets each launch.");
    setting.value = 1;
    setting.on_change = OnEnabled;
    if (!api->add_setting(mod, &setting)) {
        api->log(mod, "ERROR: could not register enable toggle; observer not started.");
        return 1;
    }
    setting = {};
    setting.size = sizeof setting;
    setting.key = "HideHud";
    setting.label = FH2_TR(api, mod, "row.HideHud.label", "Hide game HUD");
    setting.description = FH2_TR(api, mod, "row.HideHud.description", "Hide the game HUD during the cinematic, but not player labels or other mods' overlays. Resets each launch.");
    setting.value = 1;
    setting.on_change = OnHideHud;
    if (!api->add_setting(mod, &setting)) {
        api->log(mod, "ERROR: could not register HUD toggle; observer not started.");
        return 1;
    }
    setting = {};
    setting.size = sizeof setting;
    setting.key = "DelaySeconds";
    setting.label = FH2_TR(api, mod, "row.DelaySeconds.label", "Idle delay (seconds)");
    setting.description = FH2_TR(api, mod, "row.DelaySeconds.description", "10-60 seconds in steps of 5; default 20. Saved in IdleCamera.ini. Changing this restarts the timer.");
    setting.kind = FH2_SETTING_SLIDER;
    setting.min = kMinDelaySeconds;
    setting.max = kMaxDelaySeconds;
    setting.step = kDelayStepSeconds;
    setting.slider_value = static_cast<float>(delaySeconds.load());
    setting.display_scale = 1;
    setting.decimals = 0;
    setting.on_slide = OnDelay;
    if (!api->add_setting(mod, &setting)) {
        api->log(mod, "ERROR: could not register idle delay slider; observer not started.");
        return 1;
    }
    if (!api->add_command(mod, "idlecamera_status", "Show IdleCamera diagnostic state.", Status, nullptr)) {
        api->log(mod, "ERROR: could not register status command; observer not started.");
        return 1;
    }
    camera.SetGarageMode(true);
    garageAssets = InstallGarageAssets();
    HANDLE worker = CreateThread(nullptr, 0, Observe, nullptr, 0, nullptr);
    if (!worker) {
        char line[128];
        std::snprintf(line, sizeof line, "ERROR: could not start observer thread (Windows error %lu).",
                      static_cast<unsigned long>(GetLastError()));
        api->log(mod, line);
        if (garageAssets) api->clear_file(mod, nullptr);
        return 1;
    }
    if (!CloseHandle(worker)) api->log(mod, "ERROR: could not close observer thread handle.");
    return 0;
}
