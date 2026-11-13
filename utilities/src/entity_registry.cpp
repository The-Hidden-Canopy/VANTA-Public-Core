#include "vanta/world/entity_registry.hpp"

#include <limits>

namespace vanta::world {

core::EntityId EntityRegistry::create() {
    if (records_.size() >= static_cast<std::size_t>(core::EntityId::invalid_index)) {
        return {};
    }

    const auto index = static_cast<std::uint32_t>(records_.size());
    records_.push_back({1, true});
    return {index, 1};
}

bool EntityRegistry::destroy(core::EntityId entity) noexcept {
    if (!matches(entity)) {
        return false;
    }
    records_[entity.index].alive = false;
    return true;
}

bool EntityRegistry::matches(core::EntityId entity) const noexcept {
    return entity.valid() && entity.index < records_.size() && records_[entity.index].alive &&
           records_[entity.index].generation == entity.generation;
}

bool EntityRegistry::restore(std::vector<EntityRecord> records) {
    if (records.size() >= static_cast<std::size_t>(core::EntityId::invalid_index)) {
        return false;
    }
    for (const EntityRecord& record : records) {
        if (record.generation == 0) {
            return false;
        }
    }
    records_ = std::move(records);
    return true;
}

} // namespace vanta::world
