#include "GarageAssets.h"

#include <miniz.h>
#include <pugixml.hpp>

#include <windows.h>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace idle_camera {
namespace {

constexpr std::size_t kMaxXml = 4 * 1024 * 1024;
constexpr unsigned kParseFlags = pugi::parse_default | pugi::parse_comments | pugi::parse_declaration;

bool Fail(std::string* error, const std::string& message) {
    *error = message;
    return false;
}

bool Parse(const std::string& source, pugi::xml_document* doc, std::string* error) {
    if (source.empty() || source.size() > kMaxXml || source.find("<!DOCTYPE") != std::string::npos)
        return Fail(error, "empty, oversized, or DTD-containing XML");
    const auto parsed = doc->load_buffer(source.data(), source.size(), kParseFlags, pugi::encoding_auto);
    if (!parsed) return Fail(error, std::string("invalid XML: ") + parsed.description());
    return true;
}

std::string Serialize(const pugi::xml_document& doc) {
    std::ostringstream stream;
    doc.save(stream, "  ", pugi::format_default, pugi::encoding_utf8);
    return stream.str();
}

std::string Canonical(const pugi::xml_document& doc) {
    std::ostringstream stream;
    for (auto node : doc.children())
        if (node.type() != pugi::node_declaration)
            node.print(stream, "", pugi::format_raw, pugi::encoding_utf8);
    return stream.str();
}

std::size_t Count(pugi::xml_node parent, const char* name) {
    std::size_t count = 0;
    for (auto node : parent.children(name)) {
        static_cast<void>(node);
        ++count;
    }
    return count;
}

class Archive {
public:
    ~Archive() {
        if (opened_) mz_zip_reader_end(&zip_);
        if (file_) std::fclose(file_);
    }
    bool Open(const std::wstring& path, std::string* error) {
        if (_wfopen_s(&file_, path.c_str(), L"rb") || !file_)
            return Fail(error, "could not open a required game archive");
        mz_zip_zero_struct(&zip_);
        if (!mz_zip_reader_init_cfile(&zip_, file_, 0, 0))
            return Fail(error, std::string("could not read game archive: ") +
                        mz_zip_get_error_string(mz_zip_get_last_error(&zip_)));
        opened_ = true;
        return true;
    }
    bool Extract(const char* name, std::string* result, std::string* error) {
        const int index = mz_zip_reader_locate_file(&zip_, name, nullptr, MZ_ZIP_FLAG_CASE_SENSITIVE);
        mz_zip_archive_file_stat stat{};
        if (index < 0 || !mz_zip_reader_file_stat(&zip_, static_cast<mz_uint>(index), &stat) ||
            !stat.m_is_supported || stat.m_is_directory || !stat.m_uncomp_size || stat.m_uncomp_size > kMaxXml)
            return Fail(error, std::string("missing, unsupported, or oversized game archive entry: ") + name);
        result->resize(static_cast<std::size_t>(stat.m_uncomp_size));
        if (!mz_zip_reader_extract_to_mem(&zip_, static_cast<mz_uint>(index),
                                          &(*result)[0], result->size(), 0))
            return Fail(error, std::string("could not extract game archive entry: ") + name + " (" +
                        mz_zip_get_error_string(mz_zip_get_last_error(&zip_)) + ")");
        return true;
    }
    bool Close(std::string* error) {
        const bool ended = !opened_ || mz_zip_reader_end(&zip_) != 0;
        opened_ = false;
        const bool closed = !file_ || std::fclose(file_) == 0;
        file_ = nullptr;
        return (ended && closed) || Fail(error, "could not close a game archive");
    }
private:
    FILE* file_ = nullptr;
    mz_zip_archive zip_{};
    bool opened_ = false;
};

} // namespace

bool TransformGarageCinematic(const std::string& source, std::string* result, std::string* error) {
    pugi::xml_document doc;
    if (!Parse(source, &doc, error)) return false;
    auto cinematic = doc.child("Cinematic");
    auto scene = cinematic.child("Scene");
    auto group = scene.child("Group");
    auto timeline = cinematic.child("Timeline");
    if (!cinematic || !group || !timeline || Count(doc, "Cinematic") != 1 ||
        Count(cinematic, "Timeline") != 1 || Count(cinematic, "Scene") != 1 ||
        Count(scene, "Group") != 1)
        return Fail(error, "unexpected garage cinematic structure");
    const std::string groupName = group.attribute("name").value();
    if (groupName != "SceneRoot" || std::strcmp(timeline.attribute("duration").value(), "71.2") != 0)
        return Fail(error, "unexpected garage scene name or duration");
    cinematic.attribute("name").set_value("IdleCameraGarage");
    timeline.attribute("looping").set_value("true");

    std::map<std::string, std::string> allowed;
    int removedObjects = 0;
    for (auto node = group.first_child(); node;) {
        auto next = node.next_sibling();
        if (node.type() == pugi::node_element) {
            const std::string type = node.name();
            if (type != "Camera" && type != "TargetObject" && type != "Director") {
                group.remove_child(node);
                ++removedObjects;
            } else {
                const std::string name = node.attribute("name").value();
                if (name.empty() || !allowed.emplace(name, type).second)
                    return Fail(error, "unnamed or duplicate garage scene object");
                if (type == "Director") {
                    for (auto attr = node.first_attribute(); attr;) {
                        auto following = attr.next_attribute();
                        if (std::strcmp(attr.name(), "name") && std::strcmp(attr.name(), "CurrentCamera"))
                            node.remove_attribute(attr);
                        attr = following;
                    }
                }
            }
        }
        node = next;
    }
    int removedTracks = 0;
    for (auto track = timeline.child("Track"); track;) {
        auto next = track.next_sibling("Track");
        const std::string path = track.attribute("path").value();
        const auto first = path.find('.');
        const auto second = first == std::string::npos ? first : path.find('.', first + 1);
        if (first == std::string::npos || second == std::string::npos ||
            path.find('.', second + 1) != std::string::npos || path.substr(0, first) != groupName)
            return Fail(error, "unexpected garage animation track path");
        const auto object = allowed.find(path.substr(first + 1, second - first - 1));
        if (object == allowed.end() || (object->second == "Director" && path.substr(second + 1) != "CurrentCamera")) {
            timeline.remove_child(track);
            ++removedTracks;
        }
        track = next;
    }
    int retargeted = 0;
    for (auto item : cinematic.select_nodes(".//*[@space]")) {
        auto attr = item.node().attribute("space");
        std::string space = attr.value();
        if (space.rfind("car:ui1:", 0) == 0) {
            std::size_t pos = 0;
            while ((pos = space.find("car:ui1:", pos)) != std::string::npos) {
                space.replace(pos, 8, "car:player1:");
                pos += 12;
            }
            attr.set_value(space.c_str());
            ++retargeted;
        } else if (space.rfind("car:", 0) == 0) {
            return Fail(error, "unexpected garage car binding");
        }
    }
    std::size_t cuts = 0;
    for (auto track : timeline.children("Track")) {
        if (std::strcmp(track.attribute("path").value(), "SceneRoot.ForzaDirector001.CurrentCamera")) continue;
        for (auto cut : track.children("Key")) {
            const auto object = allowed.find(cut.attribute("value").value());
            if (object == allowed.end() || object->second != "Camera")
                return Fail(error, "garage cut refers to a missing camera");
            ++cuts;
        }
    }
    if (cuts != 12 || retargeted != 26 || Count(group, "Camera") != 13 ||
        Count(group, "TargetObject") != 13 || Count(timeline, "Track") != 92 ||
        removedObjects != 2 || removedTracks != 2 ||
        cinematic.select_node(".//CarProxy") || cinematic.select_node(".//AudioEvent"))
        return Fail(error, "garage camera-only validation failed");
    *result = Serialize(doc);
    return true;
}

bool TransformGarageEntities(const std::string& source, std::string* result, std::string* error) {
    pugi::xml_document doc;
    if (!Parse(source, &doc, error)) return false;
    auto root = doc.child("entity_group");
    if (!root || Count(doc, "entity_group") != 1 ||
        std::strcmp(root.attribute("id").value(), "track_route") ||
        doc.select_node("//entity[@id='idlecamera_cinematic']"))
        return Fail(error, "unexpected or already modified freeroam entity group");
    auto entity = root.append_child("entity");
    entity.append_attribute("id") = "idlecamera_cinematic";
    auto component = entity.append_child("component");
    component.append_attribute("type") = "CutsceneComponent";
    component.append_attribute("id") = "camera";
    auto filename = component.append_child("property");
    filename.append_attribute("id") = "FileName";
    filename.append_attribute("value") = "IdleCamera\\IdleCameraGarage.xml";
    auto grid = component.append_child("property");
    grid.append_attribute("id") = "SetGridIndex";
    grid.append_attribute("value") = "false";
    *result = Serialize(doc);
    return true;
}

bool PrepareGarageAssets(const wchar_t* mount, GarageAssets* result, std::string* error) {
    if (!mount || !*mount) return Fail(error, "game Mount folder unavailable");
    const std::wstring media = std::wstring(mount) + L"\\media\\";
    std::string source;
    Archive cinematic;
    if (!cinematic.Open(media + L"Cinematics.zip", error) ||
        !cinematic.Extract("Global/Autoshow/autoshow_cameras_01.xml", &source, error) ||
        !cinematic.Close(error) || !TransformGarageCinematic(source, &result->cinematic, error))
        return false;
    Archive entities;
    if (!entities.Open(media + L"EntityModel.zip", error) ||
        !entities.Extract("entities_offline_freeroam.xml", &source, error) ||
        !TransformGarageEntities(source, &result->mainland, error) ||
        !entities.Extract("entities_offline_freeroam_island.xml", &source, error) ||
        !TransformGarageEntities(source, &result->island, error) || !entities.Close(error))
        return false;
    return true;
}

bool CompatibleGarageOverride(const std::wstring& path, const std::string& generated, std::string* error) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        const DWORD code = GetLastError();
        if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND) return true;
        return Fail(error, "cannot inspect existing entity override");
    }
    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"rb") || !file)
        return Fail(error, "cannot read existing entity override");
    bool ok = std::fseek(file, 0, SEEK_END) == 0;
    const long size = ok ? std::ftell(file) : -1;
    ok = size > 0 && static_cast<std::size_t>(size) <= kMaxXml && std::fseek(file, 0, SEEK_SET) == 0;
    std::string existing;
    if (ok) {
        existing.resize(static_cast<std::size_t>(size));
        ok = std::fread(&existing[0], 1, existing.size(), file) == existing.size();
    }
    if (std::fclose(file)) ok = false;
    if (!ok) return Fail(error, "cannot read complete existing entity override");
    pugi::xml_document oldDoc, newDoc;
    if (!Parse(existing, &oldDoc, error) || !Parse(generated, &newDoc, error)) return false;
    if (Canonical(oldDoc) != Canonical(newDoc))
        return Fail(error, "existing entity override differs; refusing to replace it");
    return true;
}

bool CompatibleGarageOwner(const std::wstring& manifest, const char* relative, std::string* error) {
    const DWORD attributes = GetFileAttributesW(manifest.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        const DWORD code = GetLastError();
        if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND) return true;
        return Fail(error, "cannot inspect platform file ownership");
    }
    std::ifstream input{std::filesystem::path(manifest), std::ios::binary};
    if (!input) return Fail(error, "cannot read platform file ownership");
    std::string expected(relative);
    for (char& ch : expected) {
        if (ch == '/') ch = '\\';
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    std::string line;
    std::size_t total = 0;
    while (std::getline(input, line)) {
        total += line.size() + 1;
        if (total > 1024 * 1024) return Fail(error, "platform file ownership manifest is unexpectedly large");
        const auto tab = line.find('\t');
        if (tab == std::string::npos) continue;
        std::string path = line.substr(0, tab);
        for (char& ch : path) {
            if (ch == '/') ch = '\\';
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        }
        if (path != expected) continue;
        const auto end = line.find('\t', tab + 1);
        std::string owner = line.substr(tab + 1, end - tab - 1);
        if (!owner.empty() && owner.back() == '\r') owner.pop_back();
        if (owner != "IdleCamera")
            return Fail(error, "platform ownership manifest identifies another mod");
    }
    if (input.bad()) return Fail(error, "could not read complete platform file ownership");
    return true;
}

} // namespace idle_camera
