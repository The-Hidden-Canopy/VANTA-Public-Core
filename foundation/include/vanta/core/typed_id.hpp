#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

#include "vanta/core/status.hpp"

namespace vanta::core {

// Separate identity namespaces. A TypedId<Tag> cannot be implicitly converted
// to another tag; conversions are explicit adapters owned by the subsystem
// that knows both spaces (for example render instance <- EntityId).
template <typename Tag>
struct TypedId {
    static constexpr std::uint32_t invalid_index = std::numeric_limits<std::uint32_t>::max();

    std::uint32_t index{invalid_index};
    std::uint32_t generation{0};

    [[nodiscard]] constexpr bool valid() const noexcept { return index != invalid_index && generation != 0; }
    [[nodiscard]] constexpr std::uint64_t packed() const noexcept {
        return (static_cast<std::uint64_t>(generation) << 32U) | index;
    }
    [[nodiscard]] static constexpr TypedId unpack(std::uint64_t value) noexcept {
        return {static_cast<std::uint32_t>(value & 0xFFFFFFFFULL), static_cast<std::uint32_t>(value >> 32U)};
    }
    friend constexpr bool operator==(const TypedId&, const TypedId&) noexcept = default;
    friend constexpr auto operator<=>(const TypedId& a, const TypedId& b) noexcept { return a.packed() <=> b.packed(); }
};

// Resident resource families. Each family has its own generation space so a
// stale mesh handle can never resolve a texture slot that reused its index.
namespace id_tags {
struct Mesh {};
struct Texture {};
struct Material {};
struct MaterialSet {};
struct Skeleton {};
struct AnimationClip {};
struct AudioClip {};
struct NavData {};
struct PhysicsShape {};
struct PhysicsBody {};
struct NetworkSchema {};
struct NetworkObject {};
struct PluginService {};
struct Package {};
struct Region {};
struct Surface {};
struct SemanticAsset {};
struct RenderInstance {};
struct Light {};
struct Buffer {};
struct Pipeline {};
} // namespace id_tags

using MeshHandle = TypedId<id_tags::Mesh>;
using TextureHandle = TypedId<id_tags::Texture>;
using MaterialHandle = TypedId<id_tags::Material>;
using MaterialSetHandle = TypedId<id_tags::MaterialSet>;
using SkeletonHandle = TypedId<id_tags::Skeleton>;
using AnimationClipHandle = TypedId<id_tags::AnimationClip>;
using AudioClipHandle = TypedId<id_tags::AudioClip>;
using NavDataHandle = TypedId<id_tags::NavData>;
using PhysicsShapeHandle = TypedId<id_tags::PhysicsShape>;
using PhysicsBodyHandle = TypedId<id_tags::PhysicsBody>;
using NetworkSchemaHandle = TypedId<id_tags::NetworkSchema>;
using NetworkObjectId = TypedId<id_tags::NetworkObject>;
using PluginServiceHandle = TypedId<id_tags::PluginService>;
using PackageId = TypedId<id_tags::Package>;
using RegionId = TypedId<id_tags::Region>;
using SurfaceId = TypedId<id_tags::Surface>;
using SemanticAssetId = TypedId<id_tags::SemanticAsset>;
using RenderInstanceId = TypedId<id_tags::RenderInstance>;
using LightId = TypedId<id_tags::Light>;

// Generational slot pool used by every resident resource family. Removal
// bumps the slot generation; lookups with an older generation are rejected
// with StatusCode::stale_handle rather than aliasing the new occupant.
template <typename T, typename Tag>
class GenerationalPool {
public:
    using Handle = TypedId<Tag>;

    explicit GenerationalPool(std::size_t capacity_limit = std::numeric_limits<std::uint32_t>::max() - 1U)
        : capacity_limit_(capacity_limit) {}

    [[nodiscard]] Result<Handle> insert(T value) {
        std::uint32_t index = 0;
        if (!free_.empty()) {
            index = free_.back();
            free_.pop_back();
        } else {
            if (slots_.size() >= capacity_limit_) {
                return {{}, Status::failure(StatusFamily::core, StatusCode::capacity_exhausted,
                                            "generational pool capacity exhausted")};
            }
            index = static_cast<std::uint32_t>(slots_.size());
            slots_.push_back({});
        }
        Slot& slot = slots_[index];
        slot.value = std::move(value);
        if (slot.generation == 0U) slot.generation = 1U;
        ++live_;
        return {{index, slot.generation}, {}};
    }

    [[nodiscard]] Status validate(Handle handle) const noexcept {
        if (!handle.valid() || handle.index >= slots_.size()) {
            return {StatusFamily::core, StatusCode::not_found, {}};
        }
        const Slot& slot = slots_[handle.index];
        if (!slot.value.has_value() || slot.generation != handle.generation) {
            return {StatusFamily::core, StatusCode::stale_handle, {}};
        }
        return {};
    }

    [[nodiscard]] T* get(Handle handle) noexcept {
        return validate(handle).ok() ? &*slots_[handle.index].value : nullptr;
    }
    [[nodiscard]] const T* get(Handle handle) const noexcept {
        return validate(handle).ok() ? &*slots_[handle.index].value : nullptr;
    }

    // Replaces the payload in place and issues a new generation so holders of
    // the previous handle observe the hot replacement as stale.
    [[nodiscard]] Result<Handle> replace(Handle handle, T value) {
        if (Status s = validate(handle); !s.ok()) return {{}, std::move(s)};
        Slot& slot = slots_[handle.index];
        slot.value = std::move(value);
        slot.generation = next_generation(slot.generation);
        return {{handle.index, slot.generation}, {}};
    }

    Status erase(Handle handle) {
        if (Status s = validate(handle); !s.ok()) return s;
        Slot& slot = slots_[handle.index];
        slot.value.reset();
        slot.generation = next_generation(slot.generation);
        free_.push_back(handle.index);
        --live_;
        return {};
    }

    template <typename Fn>
    void for_each(Fn&& fn) {
        for (std::uint32_t i = 0; i < slots_.size(); ++i) {
            if (slots_[i].value) fn(Handle{i, slots_[i].generation}, *slots_[i].value);
        }
    }
    template <typename Fn>
    void for_each(Fn&& fn) const {
        for (std::uint32_t i = 0; i < slots_.size(); ++i) {
            if (slots_[i].value) fn(Handle{i, slots_[i].generation}, *slots_[i].value);
        }
    }

    [[nodiscard]] std::size_t size() const noexcept { return live_; }
    [[nodiscard]] std::size_t slot_count() const noexcept { return slots_.size(); }
    void clear() {
        for (std::uint32_t i = 0; i < slots_.size(); ++i) {
            if (slots_[i].value) {
                slots_[i].value.reset();
                slots_[i].generation = next_generation(slots_[i].generation);
                free_.push_back(i);
            }
        }
        live_ = 0;
    }

private:
    struct Slot {
        std::optional<T> value{};
        std::uint32_t generation{0};
    };
    static constexpr std::uint32_t next_generation(std::uint32_t g) noexcept { return g == 0xFFFFFFFFU ? 1U : g + 1U; }

    std::vector<Slot> slots_{};
    std::vector<std::uint32_t> free_{};
    std::size_t live_{0};
    std::size_t capacity_limit_{};
};

} // namespace vanta::core

template <typename Tag>
struct std::hash<vanta::core::TypedId<Tag>> {
    std::size_t operator()(const vanta::core::TypedId<Tag>& id) const noexcept {
        return std::hash<std::uint64_t>{}(id.packed());
    }
};
