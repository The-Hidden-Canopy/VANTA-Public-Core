#include "vanta/project/asset_reference.hpp"

#include <algorithm>
#include <set>
#include <sstream>

namespace vanta::project {

const char* to_string(AssetKind kind) noexcept {
    switch (kind) {
    case AssetKind::mesh:
        return "mesh";
    case AssetKind::texture:
        return "texture";
    case AssetKind::material:
        return "material";
    case AssetKind::audio:
        return "audio";
    case AssetKind::field:
        return "field";
    }
    return "unknown";
}

std::string validate_relative_path(std::string_view relative_path) {
    if (relative_path.empty()) {
        return "asset path must not be empty";
    }
    if (relative_path.find('\\') != std::string_view::npos) {
        return "asset path must use forward slashes, not backslashes: " + std::string(relative_path);
    }
    if (relative_path.front() == '/') {
        return "asset path must not be absolute: " + std::string(relative_path);
    }
    // A drive-letter or scheme prefix (e.g. "C:/...") is also absolute in
    // every sense this check cares about: it names a specific machine.
    if (relative_path.size() >= 2U && relative_path[1] == ':') {
        return "asset path must not be absolute: " + std::string(relative_path);
    }
    std::size_t start = 0;
    while (start <= relative_path.size()) {
        const std::size_t end = relative_path.find('/', start);
        const std::string_view component =
            relative_path.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
        if (component.empty()) {
            return "asset path must not contain an empty, leading, trailing, or doubled slash: " +
                   std::string(relative_path);
        }
        if (component == ".") {
            return "asset path must not contain a '.' component: " + std::string(relative_path);
        }
        if (component == "..") {
            return "asset path must not escape the project with '..': " + std::string(relative_path);
        }
        if (end == std::string_view::npos) break;
        start = end + 1U;
    }
    return {};
}

std::string validate(const std::vector<AssetReference>& references) {
    std::set<std::uint32_t> ids;
    std::set<std::string> paths;
    for (const AssetReference& reference : references) {
        const std::string path_error = validate_relative_path(reference.relative_path);
        if (!path_error.empty()) {
            return path_error;
        }
        if (!ids.insert(reference.id).second) {
            return "duplicate asset id: " + std::to_string(reference.id);
        }
        if (!paths.insert(reference.relative_path).second) {
            return "duplicate asset path: " + reference.relative_path;
        }
    }
    return {};
}

} // namespace vanta::project
