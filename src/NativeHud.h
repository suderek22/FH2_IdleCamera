#pragma once

#include "fh2mod.h"

#include <atomic>
#include <cstdint>

namespace idle_camera {

class NativeHud {
public:
    bool Install(const FH2ModApi* api, FH2Mod* mod, unsigned char* base);
    void Request(bool wanted);
    bool Held() const { return held_.load(); }
    bool Failed() const { return failed_.load(); }

private:
    struct Modules {
        std::uintptr_t manager = 0;
        std::uintptr_t world = 0;
        std::uintptr_t module[2]{};
        std::uintptr_t priority[2]{};
    };
    using PageFn = std::uint64_t (*)(void*, void*, void*, void*);

    static void PumpHook(FH2Context*, void* user);
    static std::uint64_t ShownHook(void*, void*, void*, void*);
    void Pump();
    bool ReadModules(Modules* result);
    int Flag(std::uintptr_t priority);
    bool Call(std::uintptr_t rva, std::uintptr_t object);
    void Release();
    void Log(const char* message);

    const FH2ModApi* api_ = nullptr;
    FH2Mod* mod_ = nullptr;
    unsigned char* base_ = nullptr;
    PageFn shown_ = nullptr;
    static NativeHud* instance_;
    std::atomic<std::uint64_t> requestAt_{0};
    std::atomic<std::uint32_t> shownThread_{0};
    std::atomic<bool> held_{false};
    Modules modules_{};
    bool owned_[2]{};
    std::atomic<bool> failed_{false};
    int reasserts_ = 0;
    bool warnedUnavailable_ = false;
    bool warnedThread_ = false;
    bool warnedLock_ = false;
    bool warnedRead_ = false;
};

} // namespace idle_camera
