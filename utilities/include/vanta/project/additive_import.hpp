#pragma once

#include "vanta/project/asset_reference.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace vanta::project {

// Additive DCC import staging. Cartographer cooks an import batch into
// candidate asset references; before anything touches the project directory
// the batch must be merged into the project's asset manifest without clobbering
// existing entries. This layer performs that manifest merge with explicit,
// receipt-recorded dispositions and fails closed on every ambiguity.
//
// Dispositions:
// - added:    the incoming id and path are both new to the manifest;
// - replaced: the incoming id exists and its new reference takes the slot
//             (the old path is released);
// - skipped:  the incoming reference is byte-identical to an existing entry
//             (id and path both equal) — nothing changes.

enum class ImportDisposition : std::uint8_t {
    added,
    replaced,
    skipped,
};

struct StagedImportDisposition {
    AssetReference reference{};
    ImportDisposition disposition{ImportDisposition::added};
    friend bool operator==(const StagedImportDisposition&, const StagedImportDisposition&) = default;
};

struct AdditiveImportReceipt {
    std::vector<AssetReference> merged{}; // complete manifest after the merge
    std::vector<StagedImportDisposition> dispositions{};
    std::string error{};                  // empty exactly when the merge succeeded

    [[nodiscard]] bool merged_ok() const noexcept { return error.empty(); }
};

// Merges an incoming import batch into an existing project manifest.
// Refuses (empty merged, error set) when: the existing manifest is invalid;
// any incoming reference has an invalid path; the batch contains duplicate
// ids or paths; an incoming id matches an existing entry with a different
// path AND replace_existing is false; or an incoming path is owned by a
// different id. On success the returned manifest satisfies validate().
[[nodiscard]] AdditiveImportReceipt
stage_additive_import(std::span<const AssetReference> existing, std::span<const AssetReference> incoming,
                      bool replace_existing);

} // namespace vanta::project
