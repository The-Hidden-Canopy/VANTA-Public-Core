#pragma once

#include <cmath>
#include <cstdint>
#include <limits>

#include "vanta/core/types.hpp"
#include "vanta/language/value.h"

namespace vanta::language {

struct EntityIdValue {
    std::uint32_t index{vanta::core::EntityId::invalid_index};
    std::uint32_t generation{0U};

    [[nodiscard]] constexpr bool valid() const noexcept {
        return index != vanta::core::EntityId::invalid_index && generation != 0U;
    }
    [[nodiscard]] constexpr std::uint64_t packed() const noexcept {
        return (static_cast<std::uint64_t>(generation) << 32U) | index;
    }
    [[nodiscard]] constexpr vanta::core::EntityId to_core() const noexcept { return {index, generation}; }
    [[nodiscard]] static constexpr EntityIdValue from_core(vanta::core::EntityId value) noexcept {
        return {value.index, value.generation};
    }
};

[[nodiscard]] inline constexpr vanta_language_entity_id_v1 to_c(EntityIdValue value) noexcept {
    return {value.index, value.generation};
}

[[nodiscard]] inline constexpr EntityIdValue from_c(vanta_language_entity_id_v1 value) noexcept {
    return {value.index, value.generation};
}

[[nodiscard]] inline bool finite_vec3(vanta_language_vec3_v1 value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

} // namespace vanta::language
