#include "vanta/audio/source_registry.hpp"

#include "vanta/core/sha256.hpp"

#include <limits>
#include <string_view>
#include <utility>

namespace vanta::audio::production {

namespace {

[[nodiscard]] bool valid_relative_path(const std::string& path, std::size_t max_bytes) noexcept {
    if (path.empty() || path.size() > max_bytes || path.front() == '/' || path.back() == '/' ||
        path.find('\\') != std::string::npos || path.find(':') != std::string::npos ||
        path.find("//") != std::string::npos) {
        return false;
    }
    std::size_t component_start = 0U;
    while (component_start < path.size()) {
        const std::size_t separator = path.find('/', component_start);
        const std::size_t component_end = separator == std::string::npos ? path.size() : separator;
        const std::string_view component(path.data() + component_start, component_end - component_start);
        if (component.empty() || component == "." || component == "..") return false;
        if (separator == std::string::npos) break;
        component_start = separator + 1U;
    }
    return true;
}

[[nodiscard]] bool valid_digest(const std::string& digest) noexcept {
    return vanta::core::is_sha256_hex(digest) && digest.find_first_not_of('0') != std::string::npos;
}

} // namespace

const char* to_string(AudioSourceRegistryStatus status) noexcept {
    switch (status) {
    case AudioSourceRegistryStatus::accepted: return "accepted";
    case AudioSourceRegistryStatus::unchanged: return "unchanged";
    case AudioSourceRegistryStatus::replaced: return "replaced";
    case AudioSourceRegistryStatus::invalid_config: return "invalid_config";
    case AudioSourceRegistryStatus::invalid_asset_id: return "invalid_asset_id";
    case AudioSourceRegistryStatus::invalid_path: return "invalid_path";
    case AudioSourceRegistryStatus::invalid_digest: return "invalid_digest";
    case AudioSourceRegistryStatus::source_too_large: return "source_too_large";
    case AudioSourceRegistryStatus::content_mismatch: return "content_mismatch";
    case AudioSourceRegistryStatus::capacity_exhausted: return "capacity_exhausted";
    case AudioSourceRegistryStatus::duplicate_path: return "duplicate_path";
    case AudioSourceRegistryStatus::identity_conflict: return "identity_conflict";
    case AudioSourceRegistryStatus::stale_generation: return "stale_generation";
    }
    return "unknown";
}

AudioSourceRegistry::AudioSourceRegistry(AudioSourceRegistryConfig config)
    : config_(config), valid_(config.valid()) {}

AudioSourceRegistryResult AudioSourceRegistry::result(AudioSourceRegistryStatus status,
                                                      std::string diagnostic) const {
    return {.status = status, .generation = generation_, .diagnostic = std::move(diagnostic)};
}

bool AudioSourceRegistry::generation_available() const noexcept {
    return generation_ != std::numeric_limits<std::uint64_t>::max();
}

std::uint64_t AudioSourceRegistry::next_generation() noexcept {
    ++generation_;
    return generation_;
}

AudioSourceRegistryResult AudioSourceRegistry::validate(const AudioSourceIdentity& candidate) const {
    if (!valid_) return result(AudioSourceRegistryStatus::invalid_config, "audio source registry configuration is invalid");
    if (candidate.asset_id == 0U) return result(AudioSourceRegistryStatus::invalid_asset_id, "audio source asset id is zero");
    if (!valid_relative_path(candidate.relative_path, config_.max_path_bytes)) {
        return result(AudioSourceRegistryStatus::invalid_path, "audio source path is not a safe relative path");
    }
    if (!valid_digest(candidate.content_sha256)) {
        return result(AudioSourceRegistryStatus::invalid_digest, "audio source content digest is not canonical SHA-256");
    }
    if (candidate.byte_size > config_.max_source_bytes) {
        return result(AudioSourceRegistryStatus::source_too_large, "audio source exceeds the configured byte budget");
    }
    return result(AudioSourceRegistryStatus::accepted);
}

AudioSourceRegistryResult AudioSourceRegistry::verify_bytes(const AudioSourceIdentity& candidate,
                                                            std::span<const std::byte> bytes) const {
    const AudioSourceRegistryResult validation = validate(candidate);
    if (validation.status != AudioSourceRegistryStatus::accepted) return validation;
    if (candidate.byte_size != bytes.size() || vanta::core::sha256_hex(bytes) != candidate.content_sha256) {
        return result(AudioSourceRegistryStatus::content_mismatch,
                      "audio source bytes do not match the declared size and SHA-256 identity");
    }
    return validation;
}

std::optional<AudioSourceRecord> AudioSourceRegistry::find_by_asset_id(std::uint64_t asset_id) const {
    const auto found = by_asset_id_.find(asset_id);
    return found == by_asset_id_.end() ? std::nullopt : std::optional<AudioSourceRecord>(found->second);
}

std::optional<AudioSourceRecord> AudioSourceRegistry::find_by_path(const std::string& relative_path) const {
    const auto path = path_to_asset_id_.find(relative_path);
    if (path == path_to_asset_id_.end()) return std::nullopt;
    return find_by_asset_id(path->second);
}

AudioSourceRegistryResult AudioSourceRegistry::admit(const AudioSourceIdentity& candidate) {
    const AudioSourceRegistryResult validation = validate(candidate);
    if (validation.status != AudioSourceRegistryStatus::accepted) return validation;
    const auto existing = by_asset_id_.find(candidate.asset_id);
    if (existing != by_asset_id_.end()) {
        if (existing->second.identity.relative_path == candidate.relative_path &&
            existing->second.identity.same_content(candidate)) {
            return result(AudioSourceRegistryStatus::unchanged, "audio source identity is already admitted");
        }
        return result(AudioSourceRegistryStatus::identity_conflict,
                      "asset id is already bound to a different audio source identity");
    }
    if (path_to_asset_id_.contains(candidate.relative_path)) {
        return result(AudioSourceRegistryStatus::duplicate_path,
                      "audio source path is already bound to another asset id");
    }
    if (by_asset_id_.size() >= config_.max_entries) {
        return result(AudioSourceRegistryStatus::capacity_exhausted, "audio source registry capacity is exhausted");
    }
    if (!generation_available()) {
        return result(AudioSourceRegistryStatus::stale_generation, "audio source registry generation is exhausted");
    }
    const std::uint64_t generation = next_generation();
    by_asset_id_.emplace(candidate.asset_id, AudioSourceRecord{candidate, generation});
    path_to_asset_id_.emplace(candidate.relative_path, candidate.asset_id);
    return result(AudioSourceRegistryStatus::accepted, "audio source identity admitted");
}

AudioSourceRegistryResult AudioSourceRegistry::admit_bytes(const AudioSourceIdentity& candidate,
                                                           std::span<const std::byte> bytes) {
    const AudioSourceRegistryResult verified = verify_bytes(candidate, bytes);
    if (verified.status != AudioSourceRegistryStatus::accepted) return verified;
    return admit(candidate);
}

AudioSourceRegistryResult AudioSourceRegistry::replace(const AudioSourceIdentity& candidate,
                                                       std::uint64_t expected_generation) {
    const AudioSourceRegistryResult validation = validate(candidate);
    if (validation.status != AudioSourceRegistryStatus::accepted) return validation;
    const auto existing = by_asset_id_.find(candidate.asset_id);
    if (existing == by_asset_id_.end()) {
        return result(AudioSourceRegistryStatus::identity_conflict, "audio source identity is not admitted");
    }
    if (existing->second.generation != expected_generation) {
        return result(AudioSourceRegistryStatus::stale_generation,
                      "audio source replacement used a stale record generation");
    }
    if (existing->second.identity.relative_path == candidate.relative_path &&
        existing->second.identity.same_content(candidate)) {
        return result(AudioSourceRegistryStatus::unchanged, "audio source identity is already current");
    }
    const auto path = path_to_asset_id_.find(candidate.relative_path);
    if (path != path_to_asset_id_.end() && path->second != candidate.asset_id) {
        return result(AudioSourceRegistryStatus::duplicate_path,
                      "replacement path is already bound to another asset id");
    }
    if (!generation_available()) {
        return result(AudioSourceRegistryStatus::stale_generation, "audio source registry generation is exhausted");
    }
    path_to_asset_id_.erase(existing->second.identity.relative_path);
    const std::uint64_t generation = next_generation();
    existing->second = AudioSourceRecord{candidate, generation};
    path_to_asset_id_[candidate.relative_path] = candidate.asset_id;
    return result(AudioSourceRegistryStatus::replaced, "audio source identity replaced explicitly");
}

AudioSourceRegistryResult AudioSourceRegistry::replace_bytes(const AudioSourceIdentity& candidate,
                                                              std::span<const std::byte> bytes,
                                                              std::uint64_t expected_generation) {
    const AudioSourceRegistryResult verified = verify_bytes(candidate, bytes);
    if (verified.status != AudioSourceRegistryStatus::accepted) return verified;
    return replace(candidate, expected_generation);
}

void AudioSourceRegistry::clear() noexcept {
    by_asset_id_.clear();
    path_to_asset_id_.clear();
}

} // namespace vanta::audio::production
