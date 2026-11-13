#include "vanta/audio/mix_snapshot.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

namespace {

using namespace vanta::audio::production;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

MixSnapshot snapshot(std::uint64_t id, std::uint32_t priority, float influence, float gain) {
    MixSnapshot value{};
    value.snapshot_id = id;
    value.priority = priority;
    value.influence = influence;
    for (MixSnapshotBus& bus : value.buses) bus.gain = gain;
    return value;
}

void test_priority_blending_is_deterministic() {
    MixSnapshotStack stack({.max_active = 2U});
    require(stack.valid(), "snapshot stack fixture must be valid");
    MixSnapshotState base{};
    base.generation = 1U;
    require(stack.upsert(snapshot(1U, 1U, 1.0F, 0.5F)).status == MixSnapshotStatus::accepted,
            "first mix snapshot must publish");
    require(stack.upsert(snapshot(2U, 2U, 0.5F, 0.2F)).status == MixSnapshotStatus::accepted,
            "higher-priority mix snapshot must publish");
    const auto evaluated = stack.evaluate(base);
    require(evaluated.has_value() && evaluated->generation == stack.generation() &&
                evaluated->buses.front().gain > 0.34F && evaluated->buses.front().gain < 0.36F,
            "priority snapshots must blend in deterministic order");

    MixSnapshot duplicate = snapshot(2U, 3U, 1.0F, 0.8F);
    require(stack.upsert(duplicate).status == MixSnapshotStatus::accepted && stack.active_count() == 2U,
            "upsert must replace one snapshot without growing past capacity");
    const auto replaced = stack.evaluate(base);
    require(replaced.has_value() && replaced->buses.front().gain > 0.79F,
            "replacement must become visible in the next evaluated state");
}

void test_generation_and_validation_boundaries() {
    MixSnapshotStack stack({.max_active = 1U});
    require(stack.upsert(snapshot(1U, 1U, 1.0F, 0.5F)).status == MixSnapshotStatus::accepted,
            "boundary stack snapshot must publish");
    require(stack.upsert(snapshot(2U, 1U, 1.0F, 0.5F)).status == MixSnapshotStatus::capacity_exhausted,
            "snapshot capacity must be explicit");
    MixSnapshot invalid = snapshot(3U, 1U, 1.0F, 0.5F);
    invalid.buses[0].gain = 9.0F;
    require(stack.upsert(invalid).status == MixSnapshotStatus::invalid_snapshot,
            "unbounded bus gain must fail closed");
    require(stack.remove(1U, 0U).status == MixSnapshotStatus::stale_generation,
            "stale snapshot removal must fail closed");
    const auto removed = stack.remove(1U, stack.generation());
    require(removed.status == MixSnapshotStatus::accepted && stack.active_count() == 0U,
            "generation-fenced removal must support rollback");
    MixSnapshotState invalid_base{};
    require(!stack.evaluate(invalid_base).has_value(), "an unanchored base state must not fabricate a mix");
    stack.clear();
}

} // namespace

int main() {
    try {
        test_priority_blending_is_deterministic();
        test_generation_and_validation_boundaries();
        std::cout << "VANTA audio mix snapshot tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "VANTA audio mix snapshot test failure: " << error.what() << '\n';
        return 1;
    }
}
