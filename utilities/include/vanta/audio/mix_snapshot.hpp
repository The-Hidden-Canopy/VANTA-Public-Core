#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace vanta::audio::production {

inline constexpr std::size_t kMixSnapshotBusCount = 6U;

struct MixSnapshotBus {
    float gain{1.0F};
    bool mute{false};

    [[nodiscard]] bool valid() const noexcept;
};

struct MixSnapshot {
    std::uint64_t snapshot_id{0U};
    std::uint32_t priority{0U};
    float influence{1.0F};
    std::array<MixSnapshotBus, kMixSnapshotBusCount> buses{};

    [[nodiscard]] bool valid() const noexcept;
};

struct MixSnapshotState {
    std::array<MixSnapshotBus, kMixSnapshotBusCount> buses{};
    std::uint64_t generation{0U};
};

enum class MixSnapshotStatus : std::uint8_t {
    accepted,
    invalid_config,
    invalid_snapshot,
    duplicate_id,
    missing_snapshot,
    stale_generation,
    capacity_exhausted,
};

[[nodiscard]] const char* to_string(MixSnapshotStatus status) noexcept;

struct MixSnapshotConfig {
    std::size_t max_active{16U};

    [[nodiscard]] bool valid() const noexcept { return max_active > 0U && max_active <= 256U; }
};

struct MixSnapshotReceipt {
    MixSnapshotStatus status{MixSnapshotStatus::invalid_config};
    std::uint64_t prior_generation{0U};
    std::uint64_t active_generation{0U};
};

// Control-side snapshot stack. Evaluation is deterministic and caller-owned;
// it does not write Mixer/World state or run on the realtime callback.
class MixSnapshotStack {
public:
    explicit MixSnapshotStack(MixSnapshotConfig config = {});

    [[nodiscard]] bool valid() const noexcept { return valid_; }
    [[nodiscard]] std::uint64_t generation() const noexcept { return generation_; }
    [[nodiscard]] std::size_t active_count() const noexcept { return snapshots_.size(); }
    [[nodiscard]] MixSnapshotReceipt upsert(const MixSnapshot& snapshot);
    [[nodiscard]] MixSnapshotReceipt remove(std::uint64_t snapshot_id, std::uint64_t expected_generation);
    [[nodiscard]] std::optional<MixSnapshotState> evaluate(const MixSnapshotState& base) const noexcept;
    void clear() noexcept;

private:
    MixSnapshotConfig config_{};
    bool valid_{false};
    std::uint64_t generation_{0U};
    std::vector<MixSnapshot> snapshots_{};
};

} // namespace vanta::audio::production
