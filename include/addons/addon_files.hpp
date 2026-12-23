#pragma once

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <unordered_map>
#include <vector>

namespace wowee::addons {

/// Files an addon ships, by the path it names them with.
///
/// "Interface\AddOns\ElvUI\Media\Textures\NormTex.tga" is a loose file in the
/// addon's own folder: no archive or manifest lists it, and its spelling need
/// not match the disk's, because the client's filesystem ignored case.

inline std::string lowerCase(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

/// Addon name in lower case -> its folder.
inline std::unordered_map<std::string, std::filesystem::path>& addonDirectories() {
    static std::unordered_map<std::string, std::filesystem::path> dirs;
    return dirs;
}

inline void registerAddonDirectory(const std::string& name, const std::filesystem::path& dir) {
    addonDirectories().try_emplace(lowerCase(name), dir);
}

/// The file on disk, or an empty path. `extensions` are tried in turn after the
/// name as given, for callers that may leave theirs off.
inline std::filesystem::path findAddonFile(const std::string& wowPath,
                                           std::initializer_list<const char*> extensions = {}) {
    std::string path = lowerCase(wowPath);
    std::replace(path.begin(), path.end(), '\\', '/');
    constexpr const char* kPrefix = "interface/addons/";
    if (path.rfind(kPrefix, 0) != 0) return {};
    std::vector<std::string> parts;
    for (const auto& part : std::filesystem::path(path.substr(std::char_traits<char>::length(kPrefix)))) {
        if (part == "..") return {};
        if (!part.empty()) parts.push_back(part.string());
    }
    if (parts.size() < 2) return {};
    const auto dir = addonDirectories().find(parts[0]);
    if (dir == addonDirectories().end()) return {};

    const auto entry = [](const std::filesystem::path& in, const std::string& name) {
        std::error_code ec;
        for (const auto& e : std::filesystem::directory_iterator(in, ec)) {
            if (lowerCase(e.path().filename().string()) == name) return e.path();
        }
        return std::filesystem::path{};
    };
    std::filesystem::path at = dir->second;
    for (size_t i = 1; i + 1 < parts.size(); ++i) {
        at = entry(at, parts[i]);
        if (at.empty()) return {};
    }
    auto found = entry(at, parts.back());
    for (const char* extension : extensions) {
        if (!found.empty()) break;
        found = entry(at, parts.back() + extension);
    }
    return found;
}

inline std::vector<uint8_t> readAddonFile(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

} // namespace wowee::addons
