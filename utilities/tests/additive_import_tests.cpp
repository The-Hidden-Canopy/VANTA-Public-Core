// Focused regression tests for additive DCC import staging into a project
// asset manifest (src/project/additive_import.cpp). Self-contained: no
// framework, nonzero exit on failure.

#include "vanta/project/additive_import.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

int g_checks = 0;
int g_failures = 0;

#define CHECK(condition)                                                                          \
    do {                                                                                          \
        ++g_checks;                                                                               \
        if (!(condition)) {                                                                       \
            ++g_failures;                                                                         \
            std::fprintf(stderr, "CHECK failed %s:%d: %s\n", __FILE__, __LINE__, #condition);     \
        }                                                                                         \
    } while (0)

using namespace vanta;

project::AssetReference ref(const std::uint32_t id, const project::AssetKind kind, const char* path) {
    project::AssetReference reference{};
    reference.id = id;
    reference.kind = kind;
    reference.relative_path = path;
    return reference;
}

bool has_disposition(const project::AdditiveImportReceipt& receipt, const std::uint32_t id,
                     const project::ImportDisposition disposition) {
    for (const project::StagedImportDisposition& entry : receipt.dispositions) {
        if (entry.reference.id == id && entry.disposition == disposition) {
            return true;
        }
    }
    return false;
}

void test_adds_new_references() {
    const std::vector<project::AssetReference> existing{ref(1U, project::AssetKind::texture, "textures/a.va")};
    const std::vector<project::AssetReference> incoming{
        ref(2U, project::AssetKind::mesh, "meshes/b.va"),
        ref(3U, project::AssetKind::texture, "textures/c.va"),
    };
    const project::AdditiveImportReceipt receipt = project::stage_additive_import(existing, incoming, false);
    CHECK(receipt.merged_ok());
    if (!receipt.merged_ok()) {
        std::fprintf(stderr, "merge refused: %s\n", receipt.error.c_str());
        return;
    }
    CHECK(receipt.merged.size() == 3U);
    CHECK(receipt.dispositions.size() == 2U);
    CHECK(has_disposition(receipt, 2U, project::ImportDisposition::added));
    CHECK(has_disposition(receipt, 3U, project::ImportDisposition::added));
    // The merged manifest satisfies the project-wide invariant.
    CHECK(project::validate(receipt.merged).empty());
}

void test_skips_identical_reimport() {
    const std::vector<project::AssetReference> existing{ref(1U, project::AssetKind::texture, "textures/a.va")};
    const std::vector<project::AssetReference> incoming{ref(1U, project::AssetKind::texture, "textures/a.va")};
    const project::AdditiveImportReceipt receipt = project::stage_additive_import(existing, incoming, false);
    CHECK(receipt.merged_ok());
    if (!receipt.merged_ok()) return;
    CHECK(receipt.merged.size() == 1U);
    CHECK(has_disposition(receipt, 1U, project::ImportDisposition::skipped));
}

void test_replaces_same_id_when_allowed() {
    const std::vector<project::AssetReference> existing{ref(1U, project::AssetKind::texture, "textures/old.va")};
    const std::vector<project::AssetReference> incoming{ref(1U, project::AssetKind::texture, "textures/new.va")};
    const project::AdditiveImportReceipt allowed = project::stage_additive_import(existing, incoming, true);
    CHECK(allowed.merged_ok());
    if (allowed.merged_ok()) {
        CHECK(allowed.merged.size() == 1U);
        CHECK(allowed.merged.front().relative_path == "textures/new.va");
        CHECK(has_disposition(allowed, 1U, project::ImportDisposition::replaced));
    }
    const project::AdditiveImportReceipt refused = project::stage_additive_import(existing, incoming, false);
    CHECK(!refused.merged_ok());
}

void test_refusals() {
    const std::vector<project::AssetReference> existing{ref(1U, project::AssetKind::texture, "textures/a.va")};
    // Invalid existing manifest (duplicate id).
    {
        const std::vector<project::AssetReference> bad{
            ref(1U, project::AssetKind::texture, "textures/a.va"),
            ref(1U, project::AssetKind::mesh, "meshes/b.va"),
        };
        const std::vector<project::AssetReference> incoming{ref(2U, project::AssetKind::mesh, "meshes/c.va")};
        CHECK(!project::stage_additive_import(bad, incoming, false).merged_ok());
    }
    // Invalid incoming path.
    {
        const std::vector<project::AssetReference> incoming{ref(2U, project::AssetKind::mesh, "../escape.va")};
        CHECK(!project::stage_additive_import(existing, incoming, false).merged_ok());
    }
    // Duplicate ids within the batch.
    {
        const std::vector<project::AssetReference> incoming{
            ref(2U, project::AssetKind::mesh, "meshes/b.va"),
            ref(2U, project::AssetKind::texture, "textures/c.va"),
        };
        CHECK(!project::stage_additive_import(existing, incoming, false).merged_ok());
    }
    // Duplicate paths within the batch.
    {
        const std::vector<project::AssetReference> incoming{
            ref(2U, project::AssetKind::mesh, "meshes/b.va"),
            ref(3U, project::AssetKind::texture, "meshes/b.va"),
        };
        CHECK(!project::stage_additive_import(existing, incoming, false).merged_ok());
    }
    // Path owned by a different existing id.
    {
        const std::vector<project::AssetReference> incoming{ref(2U, project::AssetKind::mesh, "textures/a.va")};
        CHECK(!project::stage_additive_import(existing, incoming, false).merged_ok());
    }
}

void test_empty_batches() {
    const std::vector<project::AssetReference> empty{};
    const std::vector<project::AssetReference> one{ref(9U, project::AssetKind::audio, "audio/x.va")};
    const project::AdditiveImportReceipt nothing = project::stage_additive_import(empty, empty, false);
    CHECK(nothing.merged_ok());
    CHECK(nothing.merged.empty());
    const project::AdditiveImportReceipt into_empty = project::stage_additive_import(empty, one, false);
    CHECK(into_empty.merged_ok());
    CHECK(into_empty.merged.size() == 1U);
}

void test_replaces_same_id_and_path_with_explicit_permission() {
    const std::vector<project::AssetReference> existing{ref(1U, project::AssetKind::texture, "asset.va")};
    const std::vector<project::AssetReference> incoming{ref(1U, project::AssetKind::mesh, "asset.va")};
    CHECK(!project::stage_additive_import(existing, incoming, false).merged_ok());
    const auto result = project::stage_additive_import(existing, incoming, true);
    CHECK(result.merged_ok());
    CHECK(result.merged.size() == 1U && result.merged[0] == incoming[0]);
    CHECK(has_disposition(result, 1U, project::ImportDisposition::replaced));
}

} // namespace

int main() {
    test_adds_new_references();
    test_skips_identical_reimport();
    test_replaces_same_id_when_allowed();
    test_refusals();
    test_empty_batches();
    test_replaces_same_id_and_path_with_explicit_permission();
    std::printf("additive_import_tests: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
