#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>

namespace vanta::audio::production {

inline constexpr std::uint32_t kAudioSourceRegistrySchemaVersion = 1U;

// This is source identity metadata, not a permission grant. The bytes remain
// owned by the AssetDatabase or package loader; the registry only records the
// bounded lineage needed to prevent a path from silently changing meaning.
struct AudioSourceIdentity {
    std::uint64_t asset_id{0U};
    std::string relative_path{};
    std::string content_sha256{};
    std::uint64_t byte_size{0U};

    [[nodiscard]] bool same_content(const AudioSourceIdentity& other) const noexcept {
        return content_sha256 == other.content_sha256 && byte_size == other.byte_size;
    }
};

struct AudioSourceRecord {
    AudioSourceIdentity identity{};
    std::uint64_t generation{0U};
};

struct AudioSourceRegistryConfig {
    std::size_t max_entries{4'096U};
    std::size_t max_path_bytes{1'024U};
    std::uint64_t max_source_bytes{256U * 1024U * 1024U};

    [[nodiscard]] bool valid() const noexcept {
        return max_entries > 0U && max_entries <= 1'000'000U && max_path_bytes > 0U &&
               max_path_bytes <= 16U * 1024U && max_source_bytes > 0U &&
               max_source_bytes <= 4ULL * 1024U * 1024U * 1024U;
    }
};

enum class AudioSourceRegistryStatus : std::uint8_t {
    accepted,
    unchanged,
    replaced,
    invalid_config,
    invalid_asset_id,
    invalid_path,
    invalid_digest,
    source_too_large,
    content_mismatch,
    capacity_exhausted,
    duplicate_path,
    identity_conflict,
    stale_generation,
};

[[nodiscard]] const char* to_string(AudioSourceRegistryStatus status) noexcept;

struct AudioSourceRegistryResult {
    AudioSourceRegistryStatus status{AudioSourceRegistryStatus::invalid_config};
    std::uint64_t generation{0U};
    std::string diagnostic{};

    [[nodiscard]] bool accepted() const noexcept {
        return status == AudioSourceRegistryStatus::accepted ||
               status == AudioSourceRegistryStatus::unchanged ||
               status == AudioSourceRegistryStatus::replaced;
    }
};

// Control-side source/media identity registry. It owns metadata only and has
// no filesystem, World, Studio, device, or render authority.
class AudioSourceRegistry final {
public:
    explicit AudioSourceRegistry(AudioSourceRegistryConfig config = {});

    [[nodiscard]] bool valid() const noexcept { return valid_; }
    [[nodiscard]] const AudioSourceRegistryConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::uint64_t generation() const noexcept { return generation_; }
    [[nodiscard]] std::size_t size() const noexcept { return by_asset_id_.size(); }

    [[nodiscard]] std::optional<AudioSourceRecord> find_by_asset_id(std::uint64_t asset_id) const;
    [[nodiscard]] std::optional<AudioSourceRecord> find_by_path(const std::string& relative_path) const;

    // `admit` is for a caller holding a verified manifest identity. It never
    // replaces an existing identity; use replace/replace_bytes explicitly.
    [[nodiscard]] AudioSourceRegistryResult admit(const AudioSourceIdentity& candidate);
    [[nodiscard]] AudioSourceRegistryResult admit_bytes(const AudioSourceIdentity& candidate,
                                                        std::span<const std::byte> bytes);

    // Replacement is an explicit control-side transition fenced by the record
    // generation. A stale editor/worker cannot overwrite a newer source.
    [[nodiscard]] AudioSourceRegistryResult replace(const AudioSourceIdentity& candidate,
                                                     std::uint64_t expected_generation);
    [[nodiscard]] AudioSourceRegistryResult replace_bytes(const AudioSourceIdentity& candidate,
                                                          std::span<const std::byte> bytes,
                                                          std::uint64_t expected_generation);

    // Retire records without reusing the last generation, preventing stale
    // source references from becoming valid after a clear and republish.
    void clear() noexcept;

private:
    [[nodiscard]] AudioSourceRegistryResult validate(const AudioSourceIdentity& candidate) const;
    [[nodiscard]] AudioSourceRegistryResult verify_bytes(const AudioSourceIdentity& candidate,
                                                         std::span<const std::byte> bytes) const;
    [[nodiscard]] AudioSourceRegistryResult result(AudioSourceRegistryStatus status, std::string diagnostic = {}) const;
    [[nodiscard]] bool generation_available() const noexcept;
    [[nodiscard]] std::uint64_t next_generation() noexcept;

    AudioSourceRegistryConfig config_{};
    bool valid_{false};
    std::uint64_t generation_{0U};
    std::map<std::uint64_t, AudioSourceRecord> by_asset_id_{};
    std::map<std::string, std::uint64_t> path_to_asset_id_{};
};

} // namespace vanta::audio::production
