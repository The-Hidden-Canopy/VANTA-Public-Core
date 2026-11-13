#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "vanta/package/blob_store.hpp"

namespace vanta::package {

// What a transfer must produce (chapter 122): the whole blob's SHA-256 and
// size, cut into fixed chunks each with its own SHA-256, so every chunk is
// verified as it arrives and a resumed transfer never trusts bytes it cannot
// check.
struct TransferManifest {
    std::string sha256{};
    std::uint64_t size{0U};
    std::uint32_t chunk_bytes{0U};
    std::vector<std::string> chunk_sha256{};

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] std::uint32_t chunk_count() const noexcept { return static_cast<std::uint32_t>(chunk_sha256.size()); }
};

[[nodiscard]] TransferManifest make_transfer_manifest(std::span<const std::byte> bytes, std::uint32_t chunk_bytes);

// Supplies the bytes of [offset, offset + length) from wherever the asset
// lives (a peer, a package server, a disc). It may fail or lie; the transfer
// verifies everything it returns.
using ChunkSource =
    std::function<std::optional<std::vector<std::byte>>(std::uint64_t offset, std::size_t length, std::string& error)>;

struct TransferProgress {
    std::uint32_t chunks_total{0U};
    std::uint32_t chunks_verified{0U};
    // Verified chunks found in the journal when this transfer object began.
    std::uint32_t resumed_chunks{0U};
    // Journaled chunks whose staged bytes no longer verified and were refetched.
    std::uint32_t discarded_chunks{0U};
    // Chunks the source returned that failed verification (never written).
    std::uint32_t rejected_chunks{0U};
    bool published{false};
    std::string sha256{};
    std::string error{};

    [[nodiscard]] bool complete() const noexcept { return published && error.empty(); }
};

// A resumable, verified transfer into the content-addressed BlobStore
// (chapters 122, 123). Verified chunks are written to a staging file and
// recorded in a journal only after the bytes are flushed; a crash at any
// point loses at most the chunk in flight. A new ResumableTransfer over the
// same staging directory re-verifies every journaled chunk and continues
// from the first one it cannot prove. The blob is published only after the
// whole-file digest matches, and staging files are then removed.
class ResumableTransfer {
public:
    ResumableTransfer(const BlobStore& store, std::filesystem::path staging_directory, TransferManifest manifest);

    // Pulls up to `max_chunks` missing chunks (0 = until done or an error)
    // and publishes the blob once every chunk is verified.
    [[nodiscard]] TransferProgress pump(const ChunkSource& source, std::uint32_t max_chunks = 0U);
    [[nodiscard]] const TransferProgress& progress() const noexcept { return progress_; }
    [[nodiscard]] std::filesystem::path staging_path() const;
    [[nodiscard]] std::filesystem::path journal_path() const;

private:
    void recover();

    const BlobStore& store_;
    std::filesystem::path staging_directory_{};
    TransferManifest manifest_{};
    TransferProgress progress_{};
    bool recovered_{false};
};

} // namespace vanta::package
