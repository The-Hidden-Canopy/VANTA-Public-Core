// Portions derived from The Hidden Canopy LLC, VANTA_Engine.
// Source: https://github.com/The-Hidden-Canopy/VANTA_Engine
// Public-core copy licensed under Apache-2.0; see LICENSE. Original attribution retained.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vanta::audio::production {

struct BwfMetadata {
    std::string description{};
    std::string originator{};
    std::string originator_reference{};
    std::string origination_date{}; // YYYY-MM-DD
    std::string origination_time{}; // HH:MM:SS
    std::uint64_t time_reference{0U};

    [[nodiscard]] bool valid() const noexcept;
    friend bool operator==(const BwfMetadata&, const BwfMetadata&) = default;
};

enum class BwfStatus : std::uint8_t {
    accepted,
    invalid_metadata,
    invalid_wave,
    capacity_exhausted,
};

struct BwfExportResult {
    BwfStatus status{BwfStatus::invalid_wave};
    BwfMetadata metadata{};
    std::vector<std::byte> wav_bytes{};
    std::string diagnostic{};

    [[nodiscard]] bool accepted() const noexcept { return status == BwfStatus::accepted; }
};

// Adds a bounded Broadcast Wave `bext` chunk to a native RIFF/WAVE artifact.
// The operation remains in memory and preserves the existing sample payload.
[[nodiscard]] BwfExportResult export_bwf(std::span<const std::byte> wav, BwfMetadata metadata);

[[nodiscard]] std::optional<BwfMetadata> read_bwf_metadata(std::span<const std::byte> wav,
                                                            std::string* diagnostic = nullptr);

} // namespace vanta::audio::production
