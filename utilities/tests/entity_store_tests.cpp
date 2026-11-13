#include "vanta/world/entity_registry.hpp"
#include "vanta/world/component_store.hpp"
#include <iostream>
#include <stdexcept>

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

int main() {
    try {
        using namespace vanta;
        world::EntityRegistry registry;
        const auto first = registry.create();
        const auto second = registry.create();
        require(first.valid() && second.valid() && first != second, "unique identities");
        require(registry.matches(first), "live identity");
        require(!registry.matches({first.index, first.generation + 1}), "generation check");
        require(registry.destroy(first) && !registry.destroy(first), "destroy exactly once");
        const auto third = registry.create();
        require(third.index != first.index && !registry.matches(first), "dead slot not reused");
        const auto saved = registry.records();
        require(!registry.restore({{0, true}}) && registry.records() == saved, "restore atomic validation");
        require(registry.restore({{9, true}}) && registry.matches({0, 9}), "restore generation");

        world::ComponentStore<int> store;
        require(!store.set({}, 1), "invalid entity rejected");
        require(store.set(first, 10) && store.set(second, 20), "append components");
        require(store.set(first, 11) && store.entries()[0].value == 11, "update preserves order");
        const core::EntityId different_generation{first.index, first.generation + 1};
        require(!store.contains(different_generation), "full identity lookup");
        require(store.set(different_generation, 30), "generations remain distinct");
        const auto before = store.entries();
        require(!store.restore({{first, 1}, {first, 2}}) && store.entries() == before, "duplicate restore rejected");
        require(!store.restore({{{}, 1}}) && store.entries() == before, "invalid restore rejected");
        require(store.erase(second) && !store.erase(second), "erase exactly once");
        require(store.entries().size() == 2 && store.entries()[1].entity == different_generation, "erase preserves order");
        *store.get_mut(different_generation) = 31;
        require(*store.get(different_generation) == 31, "mutable lookup");
        require(store.restore({{third, 40}, {second, 50}}), "valid restore");
        require(!store.contains(first) && *store.get(second) == 50, "restored index");
        require(store.restore({}) && store.entries().empty(), "empty restore");
        std::cout << "Entity and component store tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
