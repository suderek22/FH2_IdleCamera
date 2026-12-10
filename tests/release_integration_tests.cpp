#include "fh2mod.h"
#include "fh2mod_hud.h"
#include <windows.h>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {
std::vector<FH2Setting> settings;
std::vector<std::string> files;
FH2CommandFn command = nullptr;
unsigned layerParts = 0;
bool visibilityRequested = false;
HANDLE workerFinished = nullptr;
FH2Mod* FakeMod() { return reinterpret_cast<FH2Mod*>(1); }
FH2Mod* Register(const FH2ModInfo* info) {
    return info && std::strcmp(info->version, "0.5.3") == 0 && !info->offline_only ? FakeMod() : nullptr;
}
void Log(FH2Mod*, const char* text) {
    if (std::strstr(text, "timed out waiting for game code")) SetEvent(workerFinished);
}
int AddSetting(FH2Mod*, const FH2Setting* s) {
    if (!visibilityRequested) return 0;
    settings.push_back(*s);
    return 1;
}
int UiUses(FH2Mod*, std::uint32_t uses) {
    visibilityRequested = uses == FH2_UI_USES_TIPS;
    return visibilityRequested ? 1 : 0;
}
int AddCommand(FH2Mod*, const char*, const char*, FH2CommandFn fn, void*) { command = fn; return 1; }
int AddTranslation(FH2Mod*, const char*, const char*, std::size_t) { return 1; }
int SetFile(FH2Mod*, const char* path, const void* data, std::size_t size) {
    if (!data || !size) return 0;
    files.emplace_back(path);
    return 1;
}
void ClearFile(FH2Mod*, const char*) {}
void* WaitForCode(std::uint32_t) { return nullptr; }
FH2Hook* HookInstruction(FH2Mod*, const char*, void*, FH2InstructionFn, void*) { return nullptr; }
FH2Hook* HookFunction(FH2Mod*, const char*, void*, void*, void**) { return nullptr; }
int Hooks(FH2Mod*, FH2Hook*) { return 1; }
std::uint32_t UiStatus(FH2Mod*) { return 0; }
int AddHud(FH2Mod*, const FH2HudLayer* layer) { layerParts = layer->parts; return 1; }
std::uint32_t HudStatus(FH2Mod*) { return 0; }
int Hold(FH2Mod*, int) { return 1; }
FH2HudInterface hud{};
const void* GetInterface(const char*, std::uint32_t) { return &hud; }
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) return 2;
    wchar_t temp[MAX_PATH]{}, unique[MAX_PATH]{};
    if (!GetTempPathW(MAX_PATH, temp) || !GetTempFileNameW(temp, L"icr", 0, unique)) return 2;
    if (!DeleteFileW(unique) || !CreateDirectoryW(unique, nullptr)) return 2;
    const std::wstring mods = std::wstring(unique) + L"\\fh2-mods";
    if (!CreateDirectoryW(mods.c_str(), nullptr)) return 2;
    workerFinished = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HMODULE library = LoadLibraryW(argv[1]);
    if (!library || !workerFinished) return 2;
    using Init = int (*)(const FH2ModApi*);
    const auto init = reinterpret_cast<Init>(GetProcAddress(library, "fh2mod_init"));
    if (!init) return 2;
    hud.size = sizeof hud;
    hud.add_hud_layer = AddHud;
    hud.hud_status = HudStatus;
    hud.hold_game_hud = Hold;
    FH2ModApi api{};
    api.size = sizeof api;
    api.api_version = FH2MOD_API_VERSION;
    api.azimuth_dir = unique;
    api.game_dir = argv[2];
    api.register_mod = Register;
    api.log = Log;
    api.set_file = SetFile;
    api.clear_file = ClearFile;
    api.get_interface = GetInterface;
    api.wait_for_code = WaitForCode;
    api.hook_instruction = HookInstruction;
    api.hook_function = HookFunction;
    api.enable_hooks = Hooks;
    api.disable_hooks = Hooks;
    api.ui_status = UiStatus;
    api.ui_uses = UiUses;
    api.add_setting = AddSetting;
    api.add_command = AddCommand;
    api.add_translation = AddTranslation;
    bool ok = init(&api) == 0;
    ok = ok && WaitForSingleObject(workerFinished, 10000) == WAIT_OBJECT_0;
    ok = ok && visibilityRequested && files.size() == 3 && settings.size() == 3 &&
        layerParts == FH2_HUD_PART_CHIPS;
    if (settings.size() == 3) {
        ok = ok && std::strcmp(settings[0].key, "Enabled") == 0 && settings[0].value == 1;
        ok = ok && std::strcmp(settings[1].key, "HideHud") == 0 && settings[1].value == 1;
        ok = ok && std::strcmp(settings[2].key, "DelaySeconds") == 0 &&
            settings[2].kind == FH2_SETTING_SLIDER && settings[2].min == 10 &&
            settings[2].max == 60 && settings[2].step == 5 && settings[2].slider_value == 20;
        if (settings[0].on_change && command) {
            settings[0].on_change(settings[0].user, settings[0].key, 0);
            char reply[2048]{};
            command(nullptr, "idlecamera_status", "", reply, sizeof reply);
            ok = ok && std::strstr(reply, "enabled=0") != nullptr;
        } else ok = false;
    }
    CloseHandle(workerFinished);
    ok = RemoveDirectoryW(mods.c_str()) && RemoveDirectoryW(unique) && ok;
    if (!ok) std::cerr << "Release integration checks failed; assets=" << files.size()
                       << " settings=" << settings.size() << " layer=" << layerParts << '\n';
    return ok ? 0 : 1;
}
