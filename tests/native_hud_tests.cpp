#include "NativeHud.h"

#include <windows.h>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>

using idle_camera::NativeHud;

namespace {

FH2InstructionFn pump = nullptr;
void* pumpUser = nullptr;
using PageFn = std::uint64_t (*)(void*, void*, void*, void*);
PageFn shown = nullptr;
int suspends[2]{};
int resumes = 0;
bool failSuspend = false;
bool failResume = false;
std::uintptr_t priority = 0;

void Check(bool ok, const char* message) {
    if (!ok) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void Log(FH2Mod*, const char*) {}
std::uint64_t OriginalShown(void*, void*, void*, void*) { return 7; }
FH2Hook* PointerHook(FH2Mod*, const char*, void**, void* detour, void** original) {
    shown = reinterpret_cast<PageFn>(detour);
    *original = reinterpret_cast<void*>(OriginalShown);
    return reinterpret_cast<FH2Hook*>(static_cast<std::uintptr_t>(1));
}
FH2Hook* InstructionHook(FH2Mod*, const char*, void*, FH2InstructionFn fn, void* user) {
    pump = fn;
    pumpUser = user;
    return reinterpret_cast<FH2Hook*>(static_cast<std::uintptr_t>(2));
}
int Enable(FH2Mod*, FH2Hook*) { return 1; }
void Suspend0(void*) {
    ++suspends[0];
    *reinterpret_cast<unsigned char*>(priority + 0xA8) = 1;
    if (failSuspend) RaiseException(0xE0000001, 0, 0, nullptr);
}
void Suspend1(void*) {
    ++suspends[1];
    *reinterpret_cast<unsigned char*>(priority + 0xA8) = 1;
}
void Resume(void*) {
    ++resumes;
    if (failResume) RaiseException(0xE0000002, 0, 0, nullptr);
    *reinterpret_cast<unsigned char*>(priority + 0xA8) = 0;
}

template<class T> void Put(void* where, std::size_t offset, T value) {
    std::memcpy(static_cast<unsigned char*>(where) + offset, &value, sizeof value);
}
template<std::size_t N> void Bytes(unsigned char* base, std::size_t offset, const unsigned char (&bytes)[N]) {
    std::memcpy(base + offset, bytes, N);
}
std::uintptr_t Address(void* p) { return reinterpret_cast<std::uintptr_t>(p); }

void Jump(unsigned char* base, std::size_t offset, void (*target)(void*)) {
    DWORD old = 0;
    Check(VirtualProtect(base + offset, 16, PAGE_EXECUTE_READWRITE, &old) != 0, "protect fake native code");
    const unsigned char prefix[] = {0x48, 0xB8};
    const unsigned char suffix[] = {0xFF, 0xE0};
    Bytes(base, offset, prefix);
    Put(base, offset + 2, reinterpret_cast<std::uintptr_t>(target));
    Bytes(base, offset + 10, suffix);
    FlushInstructionCache(GetCurrentProcess(), base + offset, 12);
}

struct Fixture {
    unsigned char* base = static_cast<unsigned char*>(VirtualAlloc(nullptr, 0x3700000,
        MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    alignas(8) std::array<unsigned char, 0x200> manager{}, world{}, world2{}, head{}, head2{}, node0{}, node1{},
        entry0{}, entry1{}, holder0{}, holder1{}, module0{}, module1{}, prio{}, counter{}, ui0{}, ui1{}, page{};
    FH2ModApi api{};
    NativeHud native;

    Fixture() {
        Check(base != nullptr, "allocate fake game image");
        const unsigned char pumpCode[] = {0x40,0x57,0x48,0x83,0xEC,0x60,0x48,0xC7,0x44,0x24,0x20,0xFE,0xFF,0xFF,0xFF};
        const unsigned char shownCode[] = {0x40,0x55,0x53,0x56,0x57,0x41,0x54,0x41,0x56,0x41,0x57,0x48,0x8D,0x6C,0x24,0xE0};
        const unsigned char suspendCode[] = {0x40,0x57,0x48,0x83,0xEC,0x50,0x48,0xC7,0x44,0x24,0x20,0xFE,0xFF,0xFF,0xFF,0x48,0x89,0x5C,0x24,0x60,0x48,0x89,0x74,0x24};
        const unsigned char resumeCode[] = {0x40,0x53,0x48,0x83,0xEC,0x30,0x48,0x8D,0x54,0x24,0x20,0x48,0x83,0xC1,0x50,0xE8,0x5C,0x59,0xC6,0xFF,0x48,0x8B,0x08,0xC6};
        const unsigned char set[] = {0xC6,0x81,0xA8,0,0,0,1};
        const unsigned char clear[] = {0xC6,0x81,0xA8,0,0,0,0};
        const unsigned char list[] = {0x48,0x81,0xC1,0xF8,0,0,0};
        const unsigned char lock[] = {0x48,0x8D,0x88,0x60,1,0,0};
        Bytes(base, 0x3FCD60, pumpCode); Bytes(base, 0xD38DD0, shownCode);
        Bytes(base, 0x78B0F0, suspendCode); Bytes(base, 0x78B1A0, suspendCode);
        Bytes(base, 0x785CD0, resumeCode); Bytes(base, 0x78B161, set);
        Bytes(base, 0x78B211, set); Bytes(base, 0x785CE7, clear);
        Bytes(base, 0x91A476, list); Bytes(base, 0x159C918, lock);
        Put(base, 0x2CDC628, Address(base) + 0x77B800);
        Put(base, 0x2CDC5F8, Address(base) + 0x7813D0);
        Put(base, 0x34C0F40, Address(manager.data()));
        Put(manager.data(), 0, Address(base) + 0x2CD1F20);
        Put(manager.data(), 8, Address(world.data()));
        Put(world.data(), 0xF8, Address(head.data()));
        Put(head.data(), 0, Address(node0.data()));
        Put(node0.data(), 0, Address(node1.data()));
        Put(node1.data(), 0, Address(head.data()));
        Put(node0.data(), 0x20, std::uint64_t{1});
        Put(node1.data(), 0x20, std::uint64_t{1});
        Put(node0.data(), 0x18, Address(entry0.data()));
        Put(node1.data(), 0x18, Address(entry1.data()));
        Put(entry0.data(), 0, Address(holder0.data()));
        Put(entry1.data(), 0, Address(holder1.data()));
        Put(holder0.data(), 0x10, Address(module0.data()));
        Put(holder1.data(), 0x10, Address(module1.data()));
        Put(module0.data(), 0, Address(base) + 0x2CDC7E0);
        Put(module1.data(), 0, Address(base) + 0x2CDC890);
        priority = Address(prio.data());
        Put(prio.data(), 0, Address(base) + 0x2CDC5E8);
        Put(counter.data(), 8, std::int32_t{1});
        for (auto* module : {module0.data(), module1.data()}) {
            Put(module, 0x68, priority);
            Put(module, 0x70, Address(counter.data()));
        }
        Put(base, 0x36B0418, Address(ui0.data()));
        Put(ui0.data(), 0x30, Address(ui1.data()));
        Put(page.data(), 0, Address(base) + 0x2DEF9C8);
        api.log = Log; api.hook_pointer = PointerHook; api.hook_instruction = InstructionHook;
        api.enable_hooks = Enable; api.disable_hooks = Enable;
        suspends[0] = suspends[1] = resumes = 0;
        failSuspend = failResume = false;
        Check(native.Install(&api, nullptr, base), "install native HUD hooks");
        Jump(base, 0x78B0F0, Suspend0);
        Jump(base, 0x78B1A0, Suspend1);
        Jump(base, 0x785CD0, Resume);
    }
    ~Fixture() { VirtualFree(base, 0, MEM_RELEASE); }
    void Tick() { pump(nullptr, pumpUser); }
    void Show() { Check(shown(page.data(), nullptr, nullptr, nullptr) == 7, "chain HUD shown"); }
    void Lock(bool held) { Put(ui1.data(), 0x160, std::uint64_t{held ? 1u : 0u}); }
    unsigned char& Flag() { return prio[0xA8]; }
};

void Lifecycle() {
    Fixture f;
    f.native.Request(true);
    f.Lock(true);
    f.Tick();
    Check(!f.native.Held() && !suspends[0], "no calls before observing HUD page thread");
    f.Show();
    f.Lock(false);
    f.Tick();
    Check(!f.native.Held() && !suspends[0], "no calls without UI lock");
    f.Lock(true);
    f.Flag() = 1;
    f.Tick();
    Check(!f.native.Held() && !suspends[0], "pre-hidden HUD is left alone");
    f.Flag() = 0;
    f.Tick();
    Check(f.native.Held() && suspends[0] == 1 && suspends[1] == 1 && f.Flag() == 1,
          "both modules hide a shared prioritiser");
    f.Flag() = 0;
    f.Tick();
    Check(suspends[0] == 2 && suspends[1] == 2 && f.Flag() == 1, "game show is reasserted");
    f.native.Request(false);
    f.Lock(false);
    f.Tick();
    Check(f.native.Held() && resumes == 0, "release waits for UI lock");
    f.Lock(true);
    f.Tick();
    Check(!f.native.Held() && resumes == 1 && f.Flag() == 0, "shared prioritiser resumes once");
    f.native.Request(true);
    f.Tick();
    Sleep(1050);
    f.Tick();
    Check(!f.native.Held() && resumes == 2 && f.Flag() == 0, "expired lease resumes HUD");
    f.native.Request(true);
    f.Tick();
    Put(f.world2.data(), 0xF8, Address(f.head2.data()));
    Put(f.head2.data(), 0, Address(f.head2.data()));
    Put(f.manager.data(), 8, Address(f.world2.data()));
    f.Tick();
    Check(!f.native.Held() && resumes == 2 && f.Flag() == 1, "changed world never resumes stale modules");
}

void Faults() {
    {
        Fixture f;
        f.Show(); f.Lock(true);
        failSuspend = true;
        f.native.Request(true); f.Tick();
        Check(f.native.Failed() && !f.native.Held() && resumes == 1 && f.Flag() == 0,
              "failed suspend is released and fallback disabled");
        f.Tick();
        Check(suspends[0] == 1, "failed fallback does not reacquire");
    }
    {
        Fixture f;
        f.Show(); f.Lock(true);
        f.native.Request(true); f.Tick();
        failResume = true;
        f.native.Request(false); f.Tick();
        Check(f.native.Failed() && !f.native.Held() && resumes == 1 && f.Flag() == 1,
              "failed resume is surfaced without claiming recovery");
        f.native.Request(true); f.Tick();
        Check(suspends[0] == 1, "resume failure prevents new holds");
    }
}

} // namespace

int main() {
    Lifecycle();
    Faults();
    std::cout << "Native HUD fallback lifecycle and fault tests passed.\n";
}
