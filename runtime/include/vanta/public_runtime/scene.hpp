#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include "vanta/core/math.hpp"
#include "vanta/core/types.hpp"
#include "vanta/world/component_store.hpp"
#include "vanta/world/entity_registry.hpp"

namespace vanta::public_runtime {

// Conventional public scene data. These types are independent of private
// engine World, rendering, scheduling, provenance and authority implementations.
struct Color {
    float r{1.0F}, g{1.0F}, b{1.0F}, a{1.0F};
    [[nodiscard]] bool valid() const noexcept;
    friend bool operator==(const Color&, const Color&) = default;
};
struct Transform {
    core::Vec3 position{};
    core::Quat rotation{};
    core::Vec3 scale{1.0F, 1.0F, 1.0F};
    [[nodiscard]] bool valid() const noexcept;
    friend bool operator==(const Transform&, const Transform&) = default;
};
struct Mat4 {
    // Row-major, column vectors: translation is elements[3], [7], [11].
    std::array<float, 16> elements{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    [[nodiscard]] bool finite() const noexcept;
    friend bool operator==(const Mat4&, const Mat4&) = default;
};
struct MeshInstance {
    // Caller-assigned resource identity, resolved by the renderer, never a pointer.
    std::uint32_t mesh_id{0};
    Color color{};
    [[nodiscard]] bool valid() const noexcept;
    friend bool operator==(const MeshInstance&, const MeshInstance&) = default;
};
struct SceneInstance {
    core::EntityId entity{};
    Mat4 world_matrix{};
    MeshInstance mesh{};
};
struct FrameView {
    std::uint64_t revision{1};
    std::vector<SceneInstance> instances{};
};
struct Node {
    core::EntityId entity{};
    std::string name{};
    Transform transform{};
    std::optional<core::EntityId> parent{};
    std::optional<MeshInstance> mesh{};
    friend bool operator==(const Node&, const Node&) = default;
};
struct SceneLimits {
    // Entity slots are never reused. This bounds lifetime allocations, not just
    // the live population. Restore a new scene to start a new identity domain.
    std::size_t max_entity_slots{4096};
    std::size_t max_hierarchy_depth{64};
    std::size_t max_name_bytes{128};
    [[nodiscard]] bool valid() const noexcept;
};
struct SceneSnapshot {
    std::uint64_t revision{1};
    std::vector<world::EntityRecord> registry{};
    std::vector<Node> nodes{};
    friend bool operator==(const SceneSnapshot&, const SceneSnapshot&) = default;
};
enum class CommandKind : std::uint8_t { create, destroy, transform, parent, mesh };
struct Command {
    CommandKind kind{CommandKind::create};
    core::EntityId entity{};
    std::string name{};
    Transform transform{};
    std::optional<core::EntityId> parent{};
    std::optional<MeshInstance> mesh{};
};
inline constexpr std::size_t kMaxCommandsPerBatch = 1024;
class CommandBuffer {
public:
    explicit CommandBuffer(std::size_t limit = kMaxCommandsPerBatch) noexcept;
    [[nodiscard]] bool create(std::string name, Transform transform = {},
                              std::optional<core::EntityId> parent = {},
                              std::optional<MeshInstance> mesh = {});
    [[nodiscard]] bool destroy(core::EntityId entity);
    [[nodiscard]] bool set_transform(core::EntityId entity, Transform transform);
    [[nodiscard]] bool set_parent(core::EntityId entity, std::optional<core::EntityId> parent);
    [[nodiscard]] bool set_mesh(core::EntityId entity, std::optional<MeshInstance> mesh);
    [[nodiscard]] std::span<const Command> commands() const noexcept { return commands_; }
    [[nodiscard]] bool valid() const noexcept { return !rejected_; }
private:
    bool push(Command command);
    std::size_t limit_{};
    bool rejected_{false};
    std::vector<Command> commands_{};
};
struct SceneResult {
    bool accepted{false};
    std::string error{};
    std::vector<core::EntityId> created{};
};
class Scene {
public:
    explicit Scene(SceneLimits limits = {});
    [[nodiscard]] bool valid() const noexcept { return limits_.valid(); }
    [[nodiscard]] const SceneLimits& limits() const noexcept { return limits_; }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] std::size_t size() const noexcept { return nodes_.entries().size(); }
    [[nodiscard]] bool alive(core::EntityId entity) const noexcept;
    [[nodiscard]] const Node* find(core::EntityId entity) const noexcept;
    [[nodiscard]] std::optional<Mat4> world_matrix(core::EntityId entity) const;
    [[nodiscard]] FrameView frame_view() const;
    [[nodiscard]] SceneSnapshot snapshot() const;
    // All commands commit together after graph validation, or leave the scene
    // unchanged. Created IDs are returned in command order. Creation commands
    // cannot refer to another creation's future ID in the same batch.
    [[nodiscard]] SceneResult apply(const CommandBuffer& commands);
    [[nodiscard]] SceneResult apply(std::span<const Command> commands);
    // Validates in an isolated candidate before replacing the live scene.
    // Revision values are ordinary public metadata, not authority or signatures.
    [[nodiscard]] bool restore(const SceneSnapshot& snapshot, std::string* error = nullptr);
private:
    [[nodiscard]] bool validate(std::string& error) const;
    [[nodiscard]] bool execute(const Command& command, SceneResult& result);
    SceneLimits limits_{};
    std::uint64_t revision_{1};
    world::EntityRegistry registry_{};
    world::ComponentStore<Node> nodes_{};
};
} // namespace vanta::public_runtime
