#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vanta::project {

enum class AssetKind : std::uint8_t {
    mesh,
    texture,
    material,
    // An audio source clip.
    audio,
    // A field-data asset. This model stores references, not field contents.
    field,
};

[[nodiscard]] const char* to_string(AssetKind kind) noexcept;

// One durable reference from a project to an asset file: a stable id (the
// same id world components and MeshRegistry/TextureRegistry/MaterialRegistry
// resolve against) and a path relative to the project's asset root. Never an
// absolute path or a path that escapes the project. The directory is relocatable
// and shareable without
// depending on the authoring machine's filesystem layout.
struct AssetReference {
    std::uint32_t id{0};
    AssetKind kind{AssetKind::mesh};
    std::string relative_path{};

    friend bool operator==(const AssetReference&, const AssetReference&) = default;
};

// Empty when `relative_path` is safe to package: non-empty, not absolute,
// forward-slash separated (portable across platforms; a backslash is
// rejected rather than silently reinterpreted), has no empty component (no
// leading/trailing/doubled slash), and no component is "." or "..".
[[nodiscard]] std::string validate_relative_path(std::string_view relative_path);

// Empty when every reference passes validate_relative_path, no two
// references share an id, and no two references share a relative_path
// (two ids silently reading the same file on disk is a packaging hazard,
// not a legitimate alias).
[[nodiscard]] std::string validate(const std::vector<AssetReference>& references);

} // namespace vanta::project
