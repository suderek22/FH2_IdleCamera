// Native HUD layout and UI pump based on FH2 Mod Platform's hud_layer.cpp.
#include "NativeHud.h"
#include "HudFallbackPolicy.h"

#include <windows.h>
#include <cstring>

namespace idle_camera {
namespace {

constexpr std::uintptr_t kPumpFunction = 0x3FCD60;
constexpr std::uintptr_t kPumpInstruction = 0x3FCD84;
constexpr std::uintptr_t kShownSlot = 0x2DEFE50;
constexpr std::uintptr_t kShown = 0xD38DD0;
constexpr std::uintptr_t kHudVtable = 0x2DEF9C8;
constexpr std::uintptr_t kUiGlobal = 0x36B0418;
constexpr std::uintptr_t kWorldManager = 0x34C0F40;
constexpr std::uintptr_t kManagerVtable = 0x2CD1F20;
constexpr std::uintptr_t kModuleVtable[] = {0x2CDC7E0, 0x2CDC890};
constexpr std::uintptr_t kPriorityVtable = 0x2CDC5E8;
constexpr std::uintptr_t kSuspend[] = {0x78B0F0, 0x78B1A0};
constexpr std::uintptr_t kResume = 0x785CD0;

template<class T> T Read(std::uintptr_t address) {
    return *reinterpret_cast<const T*>(address);
}

bool Signatures(unsigned char* base) {
    __try {
        const unsigned char pump[] = {0x40, 0x57, 0x48, 0x83, 0xEC, 0x60, 0x48, 0xC7, 0x44, 0x24, 0x20, 0xFE, 0xFF, 0xFF, 0xFF};
        const unsigned char shown[] = {0x40, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8D, 0x6C, 0x24, 0xE0};
        const unsigned char suspend[] = {0x40, 0x57, 0x48, 0x83, 0xEC, 0x50, 0x48, 0xC7, 0x44, 0x24, 0x20, 0xFE, 0xFF, 0xFF, 0xFF, 0x48, 0x89, 0x5C, 0x24, 0x60, 0x48, 0x89, 0x74, 0x24};
        const unsigned char resume[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8D, 0x54, 0x24, 0x20, 0x48, 0x83, 0xC1, 0x50, 0xE8, 0x5C, 0x59, 0xC6, 0xFF, 0x48, 0x8B, 0x08, 0xC6};
        const unsigned char set[] = {0xC6, 0x81, 0xA8, 0x00, 0x00, 0x00, 0x01};
        const unsigned char clear[] = {0xC6, 0x81, 0xA8, 0x00, 0x00, 0x00, 0x00};
        const unsigned char list[] = {0x48, 0x81, 0xC1, 0xF8, 0x00, 0x00, 0x00};
        const unsigned char lock[] = {0x48, 0x8D, 0x88, 0x60, 0x01, 0x00, 0x00};
        const auto address = reinterpret_cast<std::uintptr_t>(base);
        return !std::memcmp(base + kPumpFunction, pump, sizeof pump) &&
            !std::memcmp(base + kShown, shown, sizeof shown) &&
            !std::memcmp(base + kSuspend[0], suspend, sizeof suspend) &&
            !std::memcmp(base + kSuspend[1], suspend, sizeof suspend) &&
            !std::memcmp(base + kResume, resume, sizeof resume) &&
            !std::memcmp(base + 0x78B161, set, sizeof set) &&
            !std::memcmp(base + 0x78B211, set, sizeof set) &&
            !std::memcmp(base + 0x785CE7, clear, sizeof clear) &&
            !std::memcmp(base + 0x91A476, list, sizeof list) &&
            !std::memcmp(base + 0x159C918, lock, sizeof lock) &&
            Read<std::uintptr_t>(address + kPriorityVtable + 0x40) == address + 0x77B800 &&
            Read<std::uintptr_t>(address + kPriorityVtable + 0x10) == address + 0x7813D0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool LockHeld(unsigned char* base) {
    __try {
        const auto a = Read<std::uintptr_t>(reinterpret_cast<std::uintptr_t>(base) + kUiGlobal);
        const auto b = a ? Read<std::uintptr_t>(a + 0x30) : 0;
        return b && Read<std::uint64_t>(b + 0x160) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace

NativeHud* NativeHud::instance_ = nullptr;

void NativeHud::Log(const char* message) {
    api_->log(mod_, message);
}

bool NativeHud::Install(const FH2ModApi* api, FH2Mod* mod, unsigned char* base) {
    api_ = api;
    mod_ = mod;
    base_ = base;
    if (!api->hook_pointer || !base || !Signatures(base)) {
        Log("ERROR: native HUD fallback unavailable: unsupported game code or hook API.");
        return false;
    }
    instance_ = this;
    FH2Hook* shownHook = api->hook_pointer(mod, "IdleCamera: HUD page thread",
        reinterpret_cast<void**>(base + kShownSlot), reinterpret_cast<void*>(ShownHook),
        reinterpret_cast<void**>(&shown_));
    FH2Hook* pumpHook = api->hook_instruction(mod, "IdleCamera: native HUD fallback pump",
        base + kPumpInstruction, PumpHook, this);
    if (!shownHook || !pumpHook || !api->enable_hooks(mod, shownHook) || !api->enable_hooks(mod, pumpHook)) {
        if (shownHook && !api->disable_hooks(mod, shownHook))
            Log("ERROR: could not disable incomplete HUD page hook.");
        if (pumpHook && !api->disable_hooks(mod, pumpHook))
            Log("ERROR: could not disable incomplete HUD fallback pump.");
        Log("ERROR: native HUD fallback hooks unavailable.");
        return false;
    }
    Log("Native HUD fallback ready; used only when the platform HUD layer is unavailable.");
    return true;
}

void NativeHud::Request(bool wanted) {
    requestAt_.store(wanted ? GetTickCount64() : 0);
}

std::uint64_t NativeHud::ShownHook(void* page, void* b, void* c, void* d) {
    NativeHud* self = instance_;
    const auto result = self->shown_(page, b, c, d);
    __try {
        if (page && Read<std::uintptr_t>(reinterpret_cast<std::uintptr_t>(page)) ==
            reinterpret_cast<std::uintptr_t>(self->base_) + kHudVtable)
            self->shownThread_.store(GetCurrentThreadId());
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        self->shownThread_.store(0);
    }
    return result;
}

void NativeHud::PumpHook(FH2Context*, void* user) {
    static_cast<NativeHud*>(user)->Pump();
}

bool NativeHud::ReadModules(Modules* result) {
    *result = {};
    __try {
        const auto base = reinterpret_cast<std::uintptr_t>(base_);
        const auto manager = Read<std::uintptr_t>(base + kWorldManager);
        if (!manager || Read<std::uintptr_t>(manager) != base + kManagerVtable) return false;
        const auto world = Read<std::uintptr_t>(manager + 8);
        const auto head = world ? Read<std::uintptr_t>(world + 0xF8) : 0;
        if (!head) return false;
        result->manager = manager;
        result->world = world;
        auto node = Read<std::uintptr_t>(head);
        int visited = 0;
        for (; node && node != head && visited < 512; ++visited) {
            if (Read<std::uint64_t>(node + 0x20)) {
                const auto entry = Read<std::uintptr_t>(node + 0x18);
                const auto holder = entry ? Read<std::uintptr_t>(entry) : 0;
                const auto object = holder ? Read<std::uintptr_t>(holder + 0x10) : 0;
                const auto table = object ? Read<std::uintptr_t>(object) : 0;
                for (int k = 0; k < 2; ++k)
                    if (table == base + kModuleVtable[k] && !result->module[k])
                        result->module[k] = object;
            }
            node = Read<std::uintptr_t>(node);
        }
        if (node != head) return false;
        for (int k = 0; k < 2; ++k) {
            const auto m = result->module[k];
            if (!m) continue;
            const auto counter = Read<std::uintptr_t>(m + 0x70);
            const auto priority = Read<std::uintptr_t>(m + 0x68);
            if (!counter || Read<std::int32_t>(counter + 8) <= 0 || !priority ||
                Read<std::uintptr_t>(priority) != base + kPriorityVtable) return false;
            result->priority[k] = priority;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int NativeHud::Flag(std::uintptr_t priority) {
    __try {
        if (!priority) return -1;
        const auto flag = Read<unsigned char>(priority + 0xA8);
        return flag <= 1 ? flag : -1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

bool NativeHud::Call(std::uintptr_t rva, std::uintptr_t object) {
    __try {
        reinterpret_cast<void (*)(void*)>(base_ + rva)(reinterpret_cast<void*>(object));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void NativeHud::Release() {
    bool error = false;
    for (int k = 0; k < 2; ++k) {
        if (!owned_[k]) continue;
        const int flag = Flag(modules_.priority[k]);
        if (flag < 0 || (flag != 0 && !Call(kResume, modules_.module[k]))) {
            error = true;
            failed_ = true;
            break;
        }
        owned_[k] = false;
        if (flag != 0 && Flag(modules_.priority[k]) != 0) {
            error = true;
            failed_ = true;
            break;
        }
    }
    held_.store(false);
    owned_[0] = owned_[1] = false;
    if (error)
        Log("ERROR: native HUD resume failed; fallback disabled and HUD may remain hidden.");
    else
        Log("Native HUD fallback released.");
}

void NativeHud::Pump() {
    const bool wanted = HudFallbackWanted(GetTickCount64(), requestAt_.load());
    if (!wanted && !held_.load()) return;
    if (!shownThread_.load() || shownThread_.load() != GetCurrentThreadId()) {
        if (!warnedThread_) Log("ERROR: native HUD fallback waiting for the HUD page's UI thread; no native calls made.");
        warnedThread_ = true;
        return;
    }
    if (!LockHeld(base_)) {
        if (!warnedLock_) Log("ERROR: native HUD fallback cannot confirm the UI lock; no native calls made.");
        warnedLock_ = true;
        return;
    }
    Modules current;
    if (!ReadModules(&current)) {
        if (!warnedRead_) Log("ERROR: native HUD modules could not be read; native HUD calls deferred.");
        warnedRead_ = true;
        return;
    }
    warnedRead_ = false;
    if (held_.load()) {
        if (current.manager != modules_.manager || current.world != modules_.world ||
            current.module[0] != modules_.module[0] || current.module[1] != modules_.module[1] ||
            current.priority[0] != modules_.priority[0] || current.priority[1] != modules_.priority[1]) {
            held_.store(false);
            owned_[0] = owned_[1] = false;
            Log("Native HUD fallback: world or modules changed; stale objects left untouched.");
        } else if (!wanted || failed_) {
            Release();
            return;
        }
    }
    if (!wanted || failed_) return;
    bool acquired = false;
    if (!held_.load()) {
        if (!current.module[0] || !current.module[1] ||
            !HudFallbackMayAcquire(Flag(current.priority[0]), Flag(current.priority[1]))) {
            if (!warnedUnavailable_) Log("Native HUD fallback waiting: modules missing or HUD already suspended.");
            warnedUnavailable_ = true;
            return;
        }
        warnedUnavailable_ = false;
        modules_ = current;
        reasserts_ = 0;
        held_.store(true);
        acquired = true;
    }
    const int flags[] = {Flag(modules_.priority[0]), Flag(modules_.priority[1])};
    if (flags[0] < 0 || flags[1] < 0) {
        failed_ = true;
        Log("ERROR: native HUD suspend flags unreadable; attempting release.");
        Release();
        return;
    }
    for (int k = 0; k < 2; ++k) {
        if (flags[k] != 0) continue;
        owned_[k] = true;
        if (!Call(kSuspend[k], modules_.module[k])) {
            failed_ = true;
            Log("ERROR: native HUD suspend failed; attempting release and disabling fallback.");
            Release();
            return;
        }
    }
    if (Flag(modules_.priority[0]) != 1 || Flag(modules_.priority[1]) != 1) {
        failed_ = true;
        Log("ERROR: native HUD suspend did not set both flags; attempting release and disabling fallback.");
        Release();
        return;
    }
    if (acquired) {
        Log("Native HUD fallback suspended the game HUD.");
    } else if ((flags[0] == 0 || flags[1] == 0) && reasserts_++ < 5) {
        Log("Native HUD fallback reasserted the game HUD suspension.");
    }
}

} // namespace idle_camera
