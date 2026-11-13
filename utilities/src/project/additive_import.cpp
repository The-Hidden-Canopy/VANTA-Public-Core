#include "vanta/project/additive_import.hpp"

#include <string>
#include <utility>

namespace vanta::project {

AdditiveImportReceipt stage_additive_import(const std::span<const AssetReference> existing,
                                            const std::span<const AssetReference> incoming,
                                            const bool replace_existing) {
    AdditiveImportReceipt receipt{};
    const auto fail = [&receipt](std::string error) {
        receipt.error = std::move(error);
        receipt.merged.clear();
        return receipt;
    };

    const std::string existing_error = validate(std::vector<AssetReference>(existing.begin(), existing.end()));
    if (!existing_error.empty()) {
        return fail("existing project manifest is invalid: " + existing_error);
    }

    // Index the existing manifest by id and by path for conflict detection.
    // Linear scans keep the bounded manifest sizes honest; manifests are
    // small enough that clarity wins over asymptotics here.
    const auto find_by_id = [&existing](const std::uint32_t id) -> const AssetReference* {
        for (const AssetReference& reference : existing) {
            if (reference.id == id) return &reference;
        }
        return nullptr;
    };
    const auto find_by_path = [&existing](const std::string& path) -> const AssetReference* {
        for (const AssetReference& reference : existing) {
            if (reference.relative_path == path) return &reference;
        }
        return nullptr;
    };

    std::vector<AssetReference> merged(existing.begin(), existing.end());
    std::vector<StagedImportDisposition> dispositions{};
    dispositions.reserve(incoming.size());

    for (const AssetReference& candidate : incoming) {
        const std::string path_error = validate_relative_path(candidate.relative_path);
        if (!path_error.empty()) {
            return fail("incoming import reference has an invalid path: " + path_error);
        }
        for (const StagedImportDisposition& prior : dispositions) {
            if (prior.reference.id == candidate.id) {
                return fail("incoming import batch contains a duplicate id: " + std::to_string(candidate.id));
            }
            if (prior.reference.relative_path == candidate.relative_path) {
                return fail("incoming import batch contains a duplicate path: " + candidate.relative_path);
            }
        }

        const AssetReference* id_owner = find_by_id(candidate.id);
        const AssetReference* path_owner = find_by_path(candidate.relative_path);
        if (id_owner != nullptr && path_owner != nullptr) {
            if (id_owner == path_owner && *id_owner == candidate) {
                dispositions.push_back({candidate, ImportDisposition::skipped});
                continue;
            }
            if (id_owner != path_owner) {
                return fail("incoming import reference " + std::to_string(candidate.id) + " (" + candidate.relative_path +
                            ") conflicts with two distinct existing entries");
            }
        }
        if (id_owner != nullptr) {
            if (!replace_existing) {
                return fail("incoming import id " + std::to_string(candidate.id) +
                            " already exists and replacement is disabled");
            }
            for (AssetReference& current : merged) {
                if (current.id == candidate.id) {
                    current = candidate;
                    break;
                }
            }
            dispositions.push_back({candidate, ImportDisposition::replaced});
            continue;
        }
        if (path_owner != nullptr) {
            return fail("incoming import path '" + candidate.relative_path + "' is already owned by id " +
                        std::to_string(path_owner->id));
        }
        merged.push_back(candidate);
        dispositions.push_back({candidate, ImportDisposition::added});
    }

    const std::string merged_error = validate(merged);
    if (!merged_error.empty()) {
        return fail("merged project manifest is invalid: " + merged_error);
    }
    receipt.merged = std::move(merged);
    receipt.dispositions = std::move(dispositions);
    return receipt;
}

} // namespace vanta::project
