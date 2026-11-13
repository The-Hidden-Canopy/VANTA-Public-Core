#pragma once

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

#include "vanta/core/types.hpp"

namespace vanta::world {

// A small deterministic sparse component store. Entries stay insertion-ordered
// (every iteration, snapshot, and digest sees entries() in that order); a
// position index keyed by the full packed entity id (index and generation)
// makes lookup constant time instead of a scan, because per-frame extraction
// queries several stores per entity. The index is derived state only: it is
// rebuilt from entries on restore and never changes iteration order.
template <typename Component>
class ComponentStore {
public:
    struct Entry {
        core::EntityId entity{};
        Component value{};

        friend bool operator==(const Entry&, const Entry&) = default;
    };

    [[nodiscard]] bool contains(core::EntityId entity) const noexcept {
        return find_index(entity) != kMissingIndex;
    }

    [[nodiscard]] const Component* get(core::EntityId entity) const noexcept {
        const std::size_t index = find_index(entity);
        return index == kMissingIndex ? nullptr : &entries_[index].value;
    }

    [[nodiscard]] Component* get_mut(core::EntityId entity) noexcept {
        const std::size_t index = find_index(entity);
        return index == kMissingIndex ? nullptr : &entries_[index].value;
    }

    // Set preserves insertion order for existing entries and appends new ones.
    bool set(core::EntityId entity, const Component& value) {
        if (!entity.valid()) {
            return false;
        }
        const std::size_t index = find_index(entity);
        if (index != kMissingIndex) {
            entries_[index].value = value;
            return true;
        }
        const auto [slot, inserted] = positions_.emplace(entity.packed(), entries_.size());
        (void)inserted;
        try {
            entries_.push_back({entity, value});
        } catch (...) {
            positions_.erase(slot);
            throw;
        }
        return true;
    }

    bool erase(core::EntityId entity) noexcept {
        const std::size_t index = find_index(entity);
        if (index == kMissingIndex) {
            return false;
        }
        entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(index));
        positions_.erase(entity.packed());
        for (std::size_t later = index; later < entries_.size(); ++later) {
            // Every remaining entry is already indexed, so this never inserts.
            positions_.find(entries_[later].entity.packed())->second = later;
        }
        return true;
    }

    [[nodiscard]] const std::vector<Entry>& entries() const noexcept { return entries_; }

    // Used only by validated snapshot restoration. Duplicate or invalid IDs
    // are rejected before replacing the current store.
    [[nodiscard]] bool restore(std::vector<Entry> entries) {
        std::unordered_map<std::uint64_t, std::size_t> positions;
        positions.reserve(entries.size());
        for (std::size_t index = 0; index < entries.size(); ++index) {
            if (!entries[index].entity.valid()) {
                return false;
            }
            if (!positions.emplace(entries[index].entity.packed(), index).second) {
                return false;
            }
        }
        entries_ = std::move(entries);
        positions_ = std::move(positions);
        return true;
    }

private:
    static constexpr std::size_t kMissingIndex = static_cast<std::size_t>(-1);

    [[nodiscard]] std::size_t find_index(core::EntityId entity) const noexcept {
        const auto found = positions_.find(entity.packed());
        return found == positions_.end() ? kMissingIndex : found->second;
    }

    std::vector<Entry> entries_{};
    std::unordered_map<std::uint64_t, std::size_t> positions_{};
};

} // namespace vanta::world
