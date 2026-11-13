#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "vanta/core/types.hpp"

namespace vanta::world {

struct EntityRecord {
    std::uint32_t generation{1};
    bool alive{false};

    friend constexpr bool operator==(const EntityRecord&, const EntityRecord&) noexcept = default;
};

// Deterministic generational identity ownership. Component data lives in
// ComponentStore instances and is deliberately not embedded here.
class EntityRegistry {
public:
    [[nodiscard]] core::EntityId create();

    // Marks a live slot dead in place. The slot's index and generation are
    // never reused by create() (it only ever appends), so a handle captured
    // before destroy() is rejected by matches() permanently, not just until
    // the next allocation. False for an already-dead or unknown entity.
    bool destroy(core::EntityId entity) noexcept;

    [[nodiscard]] bool matches(core::EntityId entity) const noexcept;
    [[nodiscard]] const std::vector<EntityRecord>& records() const noexcept { return records_; }

    // Used only by validated snapshot restoration.
    [[nodiscard]] bool restore(std::vector<EntityRecord> records);

private:
    std::vector<EntityRecord> records_{};
};

} // namespace vanta::world
