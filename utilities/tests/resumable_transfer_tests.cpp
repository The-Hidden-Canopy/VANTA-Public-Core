#include "vanta/package/resumable_transfer.hpp"

#include "vanta/core/sha256.hpp"

#include <filesystem>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace vanta;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

std::vector<std::byte> make_blob(std::size_t size, std::uint32_t seed) {
    std::vector<std::byte> bytes(size);
    for (std::byte& byte : bytes) {
        seed = seed * 1664525U + 1013904223U;
        byte = static_cast<std::byte>(seed >> 24U);
    }
    return bytes;
}

struct Source {
    const std::vector<std::byte>& bytes;
    int calls{0};
    int fail_at_call{-1};
    int corrupt_at_call{-1};

    package::ChunkSource function() {
        return [this](std::uint64_t offset, std::size_t length, std::string& error)
                   -> std::optional<std::vector<std::byte>> {
            const int call = calls++;
            if (call == fail_at_call) {
                error = "connection reset";
                return std::nullopt;
            }
            std::vector<std::byte> chunk(bytes.begin() + static_cast<std::ptrdiff_t>(offset),
                                         bytes.begin() + static_cast<std::ptrdiff_t>(offset + length));
            if (call == corrupt_at_call) chunk[0] ^= std::byte{0xFF};
            return chunk;
        };
    }
};

void flip_byte(const std::filesystem::path& path, std::uint64_t offset) {
    std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
    file.seekg(static_cast<std::streamoff>(offset));
    char byte = 0;
    file.get(byte);
    file.seekp(static_cast<std::streamoff>(offset));
    file.put(static_cast<char>(byte ^ 0x01));
}

void test_interrupted_transfer_resumes(const std::filesystem::path& root) {
    const std::vector<std::byte> blob = make_blob(100'000U, 122U);
    const package::TransferManifest manifest = package::make_transfer_manifest(blob, 4096U);
    require(manifest.valid() && manifest.chunk_count() == 25U, "manifest must cover the blob in 25 chunks");
    const package::BlobStore store({.root = root / "store"});
    const std::filesystem::path staging = root / "staging";

    Source source{blob};
    {
        package::ResumableTransfer first(store, staging, manifest);
        const auto progress = first.pump(source.function(), 10U);
        require(progress.chunks_verified == 10U && !progress.published, "ten chunks arrive before the crash");
    } // process dies here
    source.fail_at_call = source.calls + 2;
    {
        package::ResumableTransfer second(store, staging, manifest);
        const auto progress = second.pump(source.function());
        require(progress.resumed_chunks == 10U && progress.chunks_verified == 12U &&
                    progress.error.find("connection reset") != std::string::npos && !progress.published,
                "a resumed transfer starts after the journaled chunks and stops on a source failure");
    }
    // A lying source: the corrupt chunk is rejected, never staged.
    source.fail_at_call = -1;
    source.corrupt_at_call = source.calls;
    package::ResumableTransfer third(store, staging, manifest);
    auto progress = third.pump(source.function());
    require(progress.rejected_chunks == 1U && progress.chunks_verified == 12U && !progress.published,
            "a chunk that fails verification is never written");
    const int calls_before = source.calls;
    progress = third.pump(source.function());
    require(progress.complete() && source.calls - calls_before == 13 && store.contains(manifest.sha256),
            "the transfer completes by fetching only the missing chunks");
    std::string diagnostic;
    const auto stored = store.read(manifest.sha256, diagnostic);
    require(stored.has_value() && *stored == blob, "the published blob is byte-identical: " + diagnostic);
    require(!std::filesystem::exists(third.staging_path()) && !std::filesystem::exists(third.journal_path()),
            "staging is removed after publication");

    // Already present: nothing is fetched.
    Source idle{blob};
    package::ResumableTransfer again(store, staging, manifest);
    require(again.pump(idle.function()).complete() && idle.calls == 0, "a present blob publishes without fetching");
}

void test_damaged_staging_and_torn_journal(const std::filesystem::path& root) {
    const std::vector<std::byte> blob = make_blob(50'000U, 123U);
    const package::TransferManifest manifest = package::make_transfer_manifest(blob, 4096U);
    const package::BlobStore store({.root = root / "store2"});
    const std::filesystem::path staging = root / "staging2";
    Source source{blob};
    std::filesystem::path part;
    std::filesystem::path journal;
    {
        package::ResumableTransfer first(store, staging, manifest);
        require(first.pump(source.function(), 8U).chunks_verified == 8U, "eight chunks staged");
        part = first.staging_path();
        journal = first.journal_path();
    }
    // Bit rot in chunk 3 of the staged file.
    flip_byte(part, 3U * 4096U + 17U);
    // A crash mid-append leaves a torn journal entry.
    std::filesystem::resize_file(journal, std::filesystem::file_size(journal) - 2U);
    package::ResumableTransfer resumed(store, staging, manifest);
    const auto progress = resumed.pump(source.function());
    require(progress.resumed_chunks == 3U && progress.discarded_chunks == 4U && progress.complete(),
            "resume re-proves staged chunks, refetches from the first damaged one, and completes: resumed " +
                std::to_string(progress.resumed_chunks) + " discarded " + std::to_string(progress.discarded_chunks) +
                " verified " + std::to_string(progress.chunks_verified) + " error " + progress.error);
    std::string diagnostic;
    require(store.read(manifest.sha256, diagnostic) == blob, "the repaired blob is exact");
}

void test_whole_digest_gates_publication(const std::filesystem::path& root) {
    const std::vector<std::byte> blob = make_blob(10'000U, 124U);
    package::TransferManifest manifest = package::make_transfer_manifest(blob, 4096U);
    manifest.sha256 = core::sha256_hex(make_blob(10U, 1U)); // chunks fine, whole digest wrong
    const package::BlobStore store({.root = root / "store3"});
    Source source{blob};
    package::ResumableTransfer transfer(store, root / "staging3", manifest);
    const auto progress = transfer.pump(source.function());
    require(!progress.published && progress.error.find("digest") != std::string::npos &&
                !store.contains(manifest.sha256),
            "a blob whose whole digest does not match is never published");
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) {
            std::cerr << "usage: vanta_resumable_transfer_tests <scratch-root>\n";
            return 2;
        }
        const auto scratch = std::filesystem::canonical(argv[1]);
        const auto root = scratch / ("resumable-test-" + std::to_string(
            std::chrono::steady_clock::now().time_since_epoch().count()));
        require(std::filesystem::create_directory(root), "fresh owned scratch directory");
        test_interrupted_transfer_resumes(root);
        test_damaged_staging_and_torn_journal(root);
        test_whole_digest_gates_publication(root);
        require(std::filesystem::canonical(root).parent_path() == scratch, "cleanup stays within scratch root");
        std::filesystem::remove_all(root);
        std::cout << "VANTA resumable transfer tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "VANTA resumable transfer tests failed: " << error.what() << '\n';
        return 1;
    }
}
