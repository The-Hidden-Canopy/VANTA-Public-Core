#include "vanta/audio/source_registry.hpp"

#include "vanta/core/sha256.hpp"

#include <array>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>

namespace {

using namespace vanta::audio::production;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

std::string digest(std::span<const std::byte> bytes) { return vanta::core::sha256_hex(bytes); }

AudioSourceIdentity identity(std::uint64_t asset_id, std::string path, std::span<const std::byte> bytes) {
    return {.asset_id = asset_id,
            .relative_path = std::move(path),
            .content_sha256 = digest(bytes),
            .byte_size = bytes.size()};
}

void test_admission_is_content_and_path_bound() {
    constexpr std::array<std::byte, 4> first_bytes{std::byte{0x01}, std::byte{0x02}, std::byte{0x03},
                                                    std::byte{0x04}};
    constexpr std::array<std::byte, 4> changed_bytes{std::byte{0x05}, std::byte{0x06}, std::byte{0x07},
                                                      std::byte{0x08}};
    AudioSourceRegistry registry({.max_entries = 2U, .max_path_bytes = 128U, .max_source_bytes = 64U});
    const auto first = identity(17U, "audio/first.wav", first_bytes);
    const auto admitted = registry.admit_bytes(first, first_bytes);
    require(admitted.status == AudioSourceRegistryStatus::accepted && admitted.generation == 1U,
            "verified source bytes must admit with a new generation");
    require(registry.find_by_asset_id(17U).has_value() && registry.find_by_path("audio/first.wav").has_value(),
            "admitted identity must be discoverable by id and safe relative path");

    require(registry.admit_bytes(first, first_bytes).status == AudioSourceRegistryStatus::unchanged,
            "re-admitting the same verified identity must be idempotent");
    require(registry.admit_bytes(first, changed_bytes).status == AudioSourceRegistryStatus::content_mismatch,
            "changed bytes must not pass a retained content identity");

    const auto duplicate_path = identity(18U, "audio/first.wav", first_bytes);
    require(registry.admit_bytes(duplicate_path, first_bytes).status == AudioSourceRegistryStatus::duplicate_path,
            "one relative path must not silently acquire a second asset id");

    const auto conflicting_id = identity(17U, "audio/other.wav", first_bytes);
    require(registry.admit_bytes(conflicting_id, first_bytes).status == AudioSourceRegistryStatus::identity_conflict,
            "one asset id must not silently change path identity");
}

void test_replacement_requires_generation_and_updates_indexes() {
    constexpr std::array<std::byte, 3> first_bytes{std::byte{0x11}, std::byte{0x12}, std::byte{0x13}};
    constexpr std::array<std::byte, 2> second_bytes{std::byte{0x21}, std::byte{0x22}};
    AudioSourceRegistry registry;
    const auto first = identity(21U, "takes/one.wav", first_bytes);
    require(registry.admit_bytes(first, first_bytes).accepted(), "replacement fixture must admit");
    const auto replacement = identity(21U, "takes/two.wav", second_bytes);
    require(registry.replace_bytes(replacement, second_bytes, 99U).status ==
                AudioSourceRegistryStatus::stale_generation,
            "stale source replacement must fail closed");
    const auto changed = registry.replace_bytes(replacement, second_bytes, 1U);
    require(changed.status == AudioSourceRegistryStatus::replaced && changed.generation == 2U,
            "generation-matched replacement must publish a new identity generation");
    require(!registry.find_by_path("takes/one.wav").has_value() &&
                registry.find_by_path("takes/two.wav")->generation == 2U,
            "replacement must atomically update both path indexes");

    registry.clear();
    require(registry.size() == 0U && registry.generation() == 2U,
            "clear must retire records without reusing the last generation");
    require(registry.admit_bytes(first, first_bytes).generation == 3U,
            "republish after clear must receive a fresh generation");
}

void test_admission_boundaries_fail_closed() {
    constexpr std::array<std::byte, 1> bytes{std::byte{0x31}};
    AudioSourceRegistry invalid_registry({.max_entries = 0U, .max_path_bytes = 8U, .max_source_bytes = 1U});
    require(!invalid_registry.valid() &&
                invalid_registry.admit(AudioSourceIdentity{}).status == AudioSourceRegistryStatus::invalid_config,
            "invalid registry configuration must fail closed before identity validation");
    AudioSourceRegistry registry({.max_entries = 1U, .max_path_bytes = 8U, .max_source_bytes = 1U});
    const auto valid = identity(31U, "a.wav", bytes);
    require(registry.admit_bytes(valid, bytes).accepted(), "boundary fixture must admit");
    require(registry.admit(AudioSourceIdentity{.asset_id = 32U,
                                               .relative_path = "../escape.wav",
                                               .content_sha256 = valid.content_sha256,
                                               .byte_size = 1U})
                .status == AudioSourceRegistryStatus::invalid_path,
            "path traversal must fail closed");
    require(registry.admit(AudioSourceIdentity{.asset_id = 32U,
                                               .relative_path = "b.wav",
                                               .content_sha256 = "not-a-digest",
                                               .byte_size = 1U})
                .status == AudioSourceRegistryStatus::invalid_digest,
            "non-canonical content identity must fail closed");
    require(registry.admit(AudioSourceIdentity{.asset_id = 32U,
                                               .relative_path = "b.wav",
                                               .content_sha256 = valid.content_sha256,
                                               .byte_size = 2U})
                .status == AudioSourceRegistryStatus::source_too_large,
            "oversized source metadata must fail closed");
    require(registry.admit_bytes(identity(32U, "b.wav", bytes), bytes).status ==
                AudioSourceRegistryStatus::capacity_exhausted,
            "registry capacity must be bounded");
}

} // namespace

int main() {
    try {
        test_admission_is_content_and_path_bound();
        test_replacement_requires_generation_and_updates_indexes();
        test_admission_boundaries_fail_closed();
        std::cout << "VANTA audio source registry tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "VANTA audio source registry test failure: " << error.what() << '\n';
        return 1;
    }
}
