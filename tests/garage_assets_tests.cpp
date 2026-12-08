#include "GarageAssets.h"

#include <miniz.h>
#include <windows.h>
#include <cstdio>
#include <iostream>
#include <string>

using namespace idle_camera;

namespace {
int failures = 0;
void Check(bool ok, const char* message) {
    if (!ok) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

std::string Fixture() {
    std::string xml = "<Cinematic name='Example'><Scene><Group name='SceneRoot'>";
    for (int i = 0; i < 13; ++i) {
        xml += "<Camera name='c" + std::to_string(i) + "' space='car:ui1:x'/>";
        xml += "<TargetObject name='t" + std::to_string(i) + "' space='car:ui1:x'/>";
    }
    xml += "<Director name='ForzaDirector001' CurrentCamera='c0' Other='1'/><CarProxy name='car'/><AudioEvent name='audio'/>";
    xml += "</Group></Scene><Timeline duration='71.2' looping='false'>";
    xml += "<Track path='SceneRoot.ForzaDirector001.CurrentCamera'>";
    for (int i = 0; i < 12; ++i) xml += "<Key value='c" + std::to_string(i) + "'/>";
    xml += "</Track>";
    for (int i = 0; i < 91; ++i) xml += "<Track path='SceneRoot.c0.field'/>";
    xml += "<Track path='SceneRoot.car.field'/><Track path='SceneRoot.audio.field'/></Timeline></Cinematic>";
    return xml;
}

void WriteZip(const std::wstring& path, const char* name, const std::string& data,
              const char* secondName = nullptr) {
    FILE* file = nullptr;
    Check(_wfopen_s(&file, path.c_str(), L"wb") == 0 && file, "open synthetic archive");
    if (!file) return;
    mz_zip_archive zip{};
    Check(mz_zip_writer_init_cfile(&zip, file, 0) != 0, "initialize synthetic archive");
    Check(mz_zip_writer_add_mem(&zip, name, data.data(), data.size(), MZ_BEST_SPEED) != 0, "write synthetic entry");
    if (secondName)
        Check(mz_zip_writer_add_mem(&zip, secondName, data.data(), data.size(), MZ_BEST_SPEED) != 0,
              "write second synthetic entry");
    Check(mz_zip_writer_finalize_archive(&zip) != 0, "finalize synthetic archive");
    Check(mz_zip_writer_end(&zip) != 0, "close synthetic archive writer");
    Check(std::fclose(file) == 0, "close synthetic archive file");
}
}

int wmain(int argc, wchar_t** argv) {
    std::string result, error;
    const std::string fixture = Fixture();
    Check(TransformGarageCinematic(fixture, &result, &error), "valid camera fixture");
    Check(result.find("car:ui1:") == std::string::npos && result.find("car:player1:") != std::string::npos,
          "retarget player bindings");
    auto invalid = fixture;
    invalid.replace(invalid.find("car:ui1:"), 8, "car:other:");
    Check(!TransformGarageCinematic(invalid, &result, &error), "reject unexpected car binding");
    invalid = fixture;
    invalid.replace(invalid.find("value='c0'"), 10, "value='missing'");
    Check(!TransformGarageCinematic(invalid, &result, &error), "reject missing cut camera");
    Check(!TransformGarageCinematic("<!DOCTYPE x><Cinematic/>", &result, &error), "reject DTD");
    const std::string entity = "<entity_group id='track_route'><entity id='existing'/></entity_group>";
    Check(TransformGarageEntities(entity, &result, &error), "valid entity fixture");
    Check(result.find("idlecamera_cinematic") != std::string::npos &&
          result.find("id=\"existing\"") != std::string::npos, "preserve existing entities");
    Check(!TransformGarageEntities(result, &invalid, &error), "reject already modified entity group");
    Check(!TransformGarageEntities("<entity_group id='wrong'/>", &result, &error), "reject wrong entity group");

    wchar_t temp[MAX_PATH]{}, unique[MAX_PATH]{};
    Check(GetTempPathW(MAX_PATH, temp) != 0 && GetTempFileNameW(temp, L"ica", 0, unique) != 0,
          "create temporary test location");
    if (*unique) {
        DeleteFileW(unique);
        const std::wstring root = unique;
        const std::wstring media = root + L"\\media";
        Check(CreateDirectoryW(root.c_str(), nullptr) != 0 && CreateDirectoryW(media.c_str(), nullptr) != 0,
              "create test directories");
        const auto cinematic = media + L"\\Cinematics.zip";
        const auto entities = media + L"\\EntityModel.zip";
        WriteZip(cinematic, "Global/Autoshow/autoshow_cameras_01.xml", fixture);
        WriteZip(entities, "wrong.xml", entity);
        GarageAssets assets;
        Check(!PrepareGarageAssets(root.c_str(), &assets, &error), "reject missing archive entry");
        WriteZip(entities, "entities_offline_freeroam.xml", entity, "entities_offline_freeroam_island.xml");
        Check(PrepareGarageAssets(root.c_str(), &assets, &error) &&
              assets.cinematic.find("IdleCameraGarage") != std::string::npos &&
              assets.mainland.find("idlecamera_cinematic") != std::string::npos &&
              assets.island.find("idlecamera_cinematic") != std::string::npos,
              "prepare all assets from synthetic archives");
        FILE* file = nullptr;
        if (!_wfopen_s(&file, cinematic.c_str(), L"wb") && file) {
            std::fwrite("bad", 1, 3, file);
            std::fclose(file);
        }
        Check(!PrepareGarageAssets(root.c_str(), &assets, &error), "reject corrupted archive");
        const auto overridePath = root + L"\\override.xml";
        Check(CompatibleGarageOverride(overridePath, entity, &error), "allow absent override");
        if (!_wfopen_s(&file, overridePath.c_str(), L"wb") && file) {
            std::fwrite(entity.data(), 1, entity.size(), file);
            std::fclose(file);
        }
        Check(CompatibleGarageOverride(overridePath, entity, &error), "allow identical override");
        Check(!CompatibleGarageOverride(overridePath, "<entity_group id='different'/>", &error),
              "reject differing override");
        const auto manifest = root + L"\\platform-files.txt";
        Check(CompatibleGarageOwner(manifest, "EntityModel/test.xml", &error), "allow absent manifest");
        const std::string record = "EntityModel\\test.xml\tOtherMod\tmediaoverride\n";
        if (!_wfopen_s(&file, manifest.c_str(), L"wb") && file) {
            std::fwrite(record.data(), 1, record.size(), file);
            std::fclose(file);
        }
        Check(!CompatibleGarageOwner(manifest, "entitymodel/test.xml", &error), "reject another mod's file");
        Check(CompatibleGarageOwner(manifest, "EntityModel/other.xml", &error), "allow unrelated owner");
        DeleteFileW(manifest.c_str());
        DeleteFileW(overridePath.c_str());
        DeleteFileW(cinematic.c_str());
        DeleteFileW(entities.c_str());
        RemoveDirectoryW(media.c_str());
        RemoveDirectoryW(root.c_str());
    }
    if (argc == 3) {
        GarageAssets assets;
        if (!PrepareGarageAssets(argv[1], &assets, &error)) {
            std::cerr << "FAIL: local archive generation: " << error << '\n';
            ++failures;
        } else {
            const std::wstring dir = argv[2];
            for (const auto& pair : {std::pair{L"IdleCameraGarage.xml", &assets.cinematic},
                                     std::pair{L"entities_offline_freeroam.xml", &assets.mainland},
                                     std::pair{L"entities_offline_freeroam_island.xml", &assets.island}}) {
                if (!CompatibleGarageOverride(dir + L"\\" + pair.first, *pair.second, &error)) {
                    std::cerr << "FAIL: local baseline comparison: " << error << '\n';
                    ++failures;
                }
            }
        }
    }
    return failures ? 1 : 0;
}
