#pragma once

#include <cstdint>
#include <limits>

namespace vanta::core {

using Tick = std::uint64_t;
using WorldRevision = std::uint64_t;
using Seed = std::uint64_t;

struct EntityId {
    static constexpr std::uint32_t invalid_index = std::numeric_limits<std::uint32_t>::max();

    std::uint32_t index{invalid_index};
    std::uint32_t generation{0};

    [[nodiscard]] constexpr bool valid() const noexcept {
        return index != invalid_index && generation != 0;
    }

    [[nodiscard]] constexpr std::uint64_t packed() const noexcept {
        return (static_cast<std::uint64_t>(generation) << 32U) | index;
    }

    friend constexpr bool operator==(const EntityId&, const EntityId&) noexcept = default;
};

} // namespace vanta::core

