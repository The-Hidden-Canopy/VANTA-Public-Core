#include "vanta/package/resumable_transfer.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <system_error>
#include <utility>

#include "vanta/core/sha256.hpp"
#include "vanta/platform/file_io.hpp"

namespace vanta::package {

namespace {

constexpr std::uint32_t kJournalMagic = 0x4E525456U; // "VTRN"

[[nodiscard]] std::uint64_t chunk_length(const TransferManifest& manifest, std::uint32_t chunk) noexcept {
    const std::uint64_t offset = static_cast<std::uint64_t>(chunk) * manifest.chunk_bytes;
    return std::min<std::uint64_t>(manifest.chunk_bytes, manifest.size - offset);
}

[[nodiscard]] bool write_all(platform::NativeFile& file, std::span<const std::byte> bytes) {
    std::size_t offset = 0U;
    while (offset < bytes.size()) {
        const auto written = file.write(bytes.subspan(offset));
        if (written.failed() || written.value == 0U) return false;
        offset += written.value;
    }
    return true;
}

[[nodiscard]] bool read_exact(platform::NativeFile& file, std::span<std::byte> bytes) {
    std::size_t offset = 0U;
    while (offset < bytes.size()) {
        const auto read = file.read(bytes.subspan(offset));
        if (read.failed() || read.value == 0U) return false;
        offset += read.value;
    }
    return true;
}

} // namespace

bool TransferManifest::valid() const noexcept {
    if (!core::is_sha256_hex(sha256) || size == 0U || chunk_bytes == 0U) return false;
    const std::uint64_t expected = size / chunk_bytes + (size % chunk_bytes != 0U);
    return expected <= std::numeric_limits<std::uint32_t>::max() && expected == chunk_sha256.size() &&
           std::all_of(chunk_sha256.begin(), chunk_sha256.end(), [](const std::string& digest) {
               return core::is_sha256_hex(digest);
           });
}

TransferManifest make_transfer_manifest(std::span<const std::byte> bytes, std::uint32_t chunk_bytes) {
    TransferManifest manifest{};
    if (bytes.empty() || chunk_bytes == 0U) return manifest;
    manifest.sha256 = core::sha256_hex(bytes);
    manifest.size = bytes.size();
    manifest.chunk_bytes = chunk_bytes;
    for (std::size_t offset = 0U; offset < bytes.size(); offset += chunk_bytes) {
        manifest.chunk_sha256.push_back(
            core::sha256_hex(bytes.subspan(offset, std::min<std::size_t>(chunk_bytes, bytes.size() - offset))));
    }
    return manifest;
}

ResumableTransfer::ResumableTransfer(const BlobStore& store, std::filesystem::path staging_directory,
                                     TransferManifest manifest)
    : store_(store), staging_directory_(std::move(staging_directory)), manifest_(std::move(manifest)) {
    progress_.chunks_total = manifest_.chunk_count();
    progress_.sha256 = manifest_.sha256;
}

std::filesystem::path ResumableTransfer::staging_path() const { return staging_directory_ / (manifest_.sha256 + ".part"); }

std::filesystem::path ResumableTransfer::journal_path() const {
    return staging_directory_ / (manifest_.sha256 + ".journal");
}

void ResumableTransfer::recover() {
    recovered_ = true;
    std::error_code filesystem_error;
    std::filesystem::create_directories(staging_directory_, filesystem_error);
    if (filesystem_error) {
        progress_.error = "transfer staging directory cannot be created: " +
                          staging_directory_.string() + ": " + filesystem_error.message();
        return;
    }
    // The journal records chunk indices in order; anything unreadable,
    // out of order or for a different manifest restarts from zero.
    std::uint32_t journaled = 0U;
    if (auto journal = platform::NativeFile::open(journal_path(), {.access = platform::FileAccess::read});
        journal.succeeded()) {
        std::array<std::uint32_t, 4> header{};
        std::array<std::byte, 64> digest{};
        if (read_exact(journal.value, std::as_writable_bytes(std::span(header))) &&
            read_exact(journal.value, std::span(digest)) && header[0] == kJournalMagic &&
            header[1] == manifest_.chunk_bytes && header[2] == manifest_.chunk_count() &&
            std::memcmp(digest.data(), manifest_.sha256.data(), 64U) == 0) {
            std::uint32_t index = 0U;
            while (journaled < manifest_.chunk_count() &&
                   read_exact(journal.value, std::as_writable_bytes(std::span(&index, 1))) && index == journaled) {
                ++journaled;
            }
        }
    }
    // Re-prove every journaled chunk from the staged bytes.
    std::uint32_t proven = 0U;
    if (auto staged = platform::NativeFile::open(staging_path(), {.access = platform::FileAccess::read});
        staged.succeeded()) {
        std::vector<std::byte> chunk;
        for (; proven < journaled; ++proven) {
            chunk.resize(static_cast<std::size_t>(chunk_length(manifest_, proven)));
            if (!read_exact(staged.value, chunk) || core::sha256_hex(chunk) != manifest_.chunk_sha256[proven]) break;
        }
    }
    progress_.resumed_chunks = proven;
    progress_.discarded_chunks = journaled - proven;
    progress_.chunks_verified = proven;
    // Rewrite the journal to exactly the proven prefix.
    auto journal = platform::NativeFile::open(
        journal_path(), {.access = platform::FileAccess::write, .create = true, .truncate = true});
    if (journal.failed()) {
        progress_.error = "transfer journal cannot be written at " + journal_path().string() + ": " +
                          journal.result.message;
        return;
    }
    const std::array<std::uint32_t, 4> header{kJournalMagic, manifest_.chunk_bytes, manifest_.chunk_count(), 0U};
    bool written = write_all(journal.value, std::as_bytes(std::span(header))) &&
                   write_all(journal.value, std::as_bytes(std::span(manifest_.sha256.data(), 64U)));
    for (std::uint32_t index = 0U; written && index < proven; ++index) {
        written = write_all(journal.value, std::as_bytes(std::span(&index, 1)));
    }
    if (!written || journal.value.flush_data().failed()) progress_.error = "transfer journal recovery failed";
}

TransferProgress ResumableTransfer::pump(const ChunkSource& source, std::uint32_t max_chunks) {
    if (progress_.published) return progress_;
    if (!manifest_.valid()) {
        progress_.error = "transfer manifest is invalid";
        return progress_;
    }
    progress_.error.clear();
    if (store_.contains(manifest_.sha256)) {
        std::string diagnostic;
        const auto existing = store_.read(manifest_.sha256, diagnostic);
        if (!existing || existing->size() != manifest_.size) {
            progress_.error = "existing blob failed verification: " + diagnostic;
            return progress_;
        }
        progress_.published = true;
        progress_.chunks_verified = progress_.chunks_total;
        return progress_;
    }
    if (!recovered_) recover();
    if (!progress_.error.empty()) return progress_;
    if (!source) {
        progress_.error = "transfer has no chunk source";
        return progress_;
    }

    std::uint32_t pulled = 0U;
    while (progress_.chunks_verified < progress_.chunks_total && (max_chunks == 0U || pulled < max_chunks)) {
        const std::uint32_t chunk = progress_.chunks_verified;
        const std::uint64_t offset = static_cast<std::uint64_t>(chunk) * manifest_.chunk_bytes;
        const std::uint64_t length = chunk_length(manifest_, chunk);
        std::string error;
        const std::optional<std::vector<std::byte>> bytes = source(offset, static_cast<std::size_t>(length), error);
        if (!bytes.has_value()) {
            progress_.error = "chunk " + std::to_string(chunk) + " unavailable: " + error;
            return progress_;
        }
        if (bytes->size() != length || core::sha256_hex(*bytes) != manifest_.chunk_sha256[chunk]) {
            ++progress_.rejected_chunks;
            progress_.error = "chunk " + std::to_string(chunk) + " failed verification";
            return progress_;
        }
        // Data first, then the journal entry: the journal never claims bytes
        // that are not durably staged.
        auto staged = platform::NativeFile::open(staging_path(), {.access = platform::FileAccess::write, .create = true});
        if (staged.failed() || staged.value.seek(offset).failed() || !write_all(staged.value, *bytes) ||
            staged.value.flush_data().failed()) {
            progress_.error = "chunk " + std::to_string(chunk) + " could not be staged";
            return progress_;
        }
        staged.value.close();
        auto journal = platform::NativeFile::open(journal_path(), {.access = platform::FileAccess::write});
        bool journaled = journal.succeeded();
        if (journaled) {
            const auto end = journal.value.size();
            journaled = end.succeeded() && journal.value.seek(end.value).succeeded() &&
                        write_all(journal.value, std::as_bytes(std::span(&chunk, 1))) &&
                        journal.value.flush_data().succeeded();
        }
        if (!journaled) {
            progress_.error = "chunk " + std::to_string(chunk) + " could not be journaled";
            return progress_;
        }
        ++progress_.chunks_verified;
        ++pulled;
    }
    if (progress_.chunks_verified < progress_.chunks_total) return progress_;

    // Whole-blob proof, then content-addressed publication.
    std::vector<std::byte> blob(static_cast<std::size_t>(manifest_.size));
    auto staged = platform::NativeFile::open(staging_path(), {.access = platform::FileAccess::read});
    if (staged.failed() || !read_exact(staged.value, blob) || core::sha256_hex(blob) != manifest_.sha256) {
        progress_.error = "staged blob does not match the manifest digest";
        return progress_;
    }
    staged.value.close();
    const BlobWriteResult written = store_.put(blob);
    if (!(written.stored || written.already_present) || written.sha256 != manifest_.sha256) {
        progress_.error = "blob publication failed: " + written.diagnostic;
        return progress_;
    }
    std::error_code filesystem_error;
    std::filesystem::remove(staging_path(), filesystem_error);
    std::filesystem::remove(journal_path(), filesystem_error);
    progress_.published = true;
    return progress_;
}

} // namespace vanta::package
