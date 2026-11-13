#include "vanta/audio/mix_snapshot.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace vanta::audio::production {

bool MixSnapshotBus::valid() const noexcept { return std::isfinite(gain) && gain >= 0.0F && gain <= 8.0F; }

bool MixSnapshot::valid() const noexcept {
    if (snapshot_id == 0U || !std::isfinite(influence) || influence < 0.0F || influence > 1.0F) return false;
    return std::all_of(buses.begin(), buses.end(), [](const MixSnapshotBus& bus) { return bus.valid(); });
}

const char* to_string(MixSnapshotStatus status) noexcept {
    switch (status) {
    case MixSnapshotStatus::accepted: return "accepted";
    case MixSnapshotStatus::invalid_config: return "invalid_config";
    case MixSnapshotStatus::invalid_snapshot: return "invalid_snapshot";
    case MixSnapshotStatus::duplicate_id: return "duplicate_id";
    case MixSnapshotStatus::missing_snapshot: return "missing_snapshot";
    case MixSnapshotStatus::stale_generation: return "stale_generation";
    case MixSnapshotStatus::capacity_exhausted: return "capacity_exhausted";
    }
    return "unknown";
}

MixSnapshotStack::MixSnapshotStack(MixSnapshotConfig config) : config_(config), valid_(config.valid()) {
    if (valid_) snapshots_.reserve(config_.max_active);
}

MixSnapshotReceipt MixSnapshotStack::upsert(const MixSnapshot& snapshot) {
    MixSnapshotReceipt receipt{.status = MixSnapshotStatus::invalid_config,
                               .prior_generation = generation_,
                               .active_generation = generation_};
    if (!valid_) return receipt;
    if (!snapshot.valid()) {
        receipt.status = MixSnapshotStatus::invalid_snapshot;
        return receipt;
    }
    const auto found = std::find_if(snapshots_.begin(), snapshots_.end(), [&snapshot](const MixSnapshot& current) {
        return current.snapshot_id == snapshot.snapshot_id;
    });
    if (found == snapshots_.end() && snapshots_.size() >= config_.max_active) {
        receipt.status = MixSnapshotStatus::capacity_exhausted;
        return receipt;
    }
    if (generation_ == std::numeric_limits<std::uint64_t>::max()) {
        receipt.status = MixSnapshotStatus::capacity_exhausted;
        return receipt;
    }
    if (found == snapshots_.end()) {
        snapshots_.push_back(snapshot);
    } else {
        *found = snapshot;
    }
    generation_ += 1U;
    receipt.status = MixSnapshotStatus::accepted;
    receipt.active_generation = generation_;
    return receipt;
}

MixSnapshotReceipt MixSnapshotStack::remove(std::uint64_t snapshot_id, std::uint64_t expected_generation) {
    MixSnapshotReceipt receipt{.status = MixSnapshotStatus::invalid_config,
                               .prior_generation = generation_,
                               .active_generation = generation_};
    if (!valid_) return receipt;
    if (expected_generation != generation_) {
        receipt.status = MixSnapshotStatus::stale_generation;
        return receipt;
    }
    const auto found = std::find_if(snapshots_.begin(), snapshots_.end(), [snapshot_id](const MixSnapshot& snapshot) {
        return snapshot.snapshot_id == snapshot_id;
    });
    if (found == snapshots_.end()) {
        receipt.status = MixSnapshotStatus::missing_snapshot;
        return receipt;
    }
    if (generation_ == std::numeric_limits<std::uint64_t>::max()) {
        receipt.status = MixSnapshotStatus::capacity_exhausted;
        return receipt;
    }
    snapshots_.erase(found);
    generation_ += 1U;
    receipt.status = MixSnapshotStatus::accepted;
    receipt.active_generation = generation_;
    return receipt;
}

std::optional<MixSnapshotState> MixSnapshotStack::evaluate(const MixSnapshotState& base) const noexcept {
    if (!valid_ || base.generation == 0U ||
        !std::all_of(base.buses.begin(), base.buses.end(), [](const MixSnapshotBus& bus) { return bus.valid(); })) {
        return std::nullopt;
    }
    MixSnapshotState result = base;
    std::array<std::size_t, 256U> order{};
    const std::size_t count = snapshots_.size();
    for (std::size_t index = 0U; index < count; ++index) {
        order[index] = index;
        std::size_t cursor = index;
        while (cursor > 0U) {
            const MixSnapshot& left = snapshots_[order[cursor - 1U]];
            const MixSnapshot& right = snapshots_[order[cursor]];
            if (left.priority < right.priority ||
                (left.priority == right.priority && left.snapshot_id < right.snapshot_id)) {
                break;
            }
            std::swap(order[cursor - 1U], order[cursor]);
            --cursor;
        }
    }
    for (std::size_t ordered = 0U; ordered < count; ++ordered) {
        const MixSnapshot& snapshot = snapshots_[order[ordered]];
        for (std::size_t bus = 0U; bus < kMixSnapshotBusCount; ++bus) {
            const float weight = snapshot.influence;
            result.buses[bus].gain = result.buses[bus].gain * (1.0F - weight) + snapshot.buses[bus].gain * weight;
            if (weight >= 0.5F) result.buses[bus].mute = snapshot.buses[bus].mute;
        }
    }
    result.generation = generation_;
    return result;
}

void MixSnapshotStack::clear() noexcept {
    if (snapshots_.empty()) return;
    snapshots_.clear();
    if (generation_ != std::numeric_limits<std::uint64_t>::max()) generation_ += 1U;
}

} // namespace vanta::audio::production
