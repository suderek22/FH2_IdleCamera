#pragma once

#include <string>

namespace idle_camera {

struct GarageAssets {
    std::string cinematic;
    std::string mainland;
    std::string island;
};

bool TransformGarageCinematic(const std::string& source, std::string* result, std::string* error);
bool TransformGarageEntities(const std::string& source, std::string* result, std::string* error);
bool PrepareGarageAssets(const wchar_t* mount, GarageAssets* result, std::string* error);
bool CompatibleGarageOverride(const std::wstring& path, const std::string& generated, std::string* error);
bool CompatibleGarageOwner(const std::wstring& manifest, const char* relative, std::string* error);

} // namespace idle_camera
