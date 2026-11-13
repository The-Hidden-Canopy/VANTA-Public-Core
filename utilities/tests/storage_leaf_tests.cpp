#include "vanta/package/blob_store.hpp"
#include "vanta/package/resumable_transfer.hpp"
#include "vanta/platform/file_io.hpp"

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

int main(int argc, char** argv) {
    try {
        require(argc == 2, "a test scratch root is required");
        const auto root = std::filesystem::path(argv[1]) /
            ("storage-leaf-tests-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        require(std::filesystem::create_directory(root), "fresh scratch directory required");
        const std::array<std::byte, 4> bytes{std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}};
        const vanta::package::BlobStore store({root, 4});
        const auto first = store.put(bytes);
        require(first.stored && !first.already_present && first.bytes == 4, "store new content");
        const auto second = store.put(bytes);
        require(!second.stored && second.already_present && second.sha256 == first.sha256, "deduplicate content");
        std::string diagnostic;
        const auto read = store.read(first.sha256, diagnostic);
        require(read && *read == std::vector<std::byte>(bytes.begin(), bytes.end()), "read and verify content");
        require(store.path_for("../bad").empty() && !store.contains("../bad") &&
                !store.read("../bad", diagnostic), "reject noncanonical digest");
        auto manifest = vanta::package::make_transfer_manifest(bytes, 2);
        auto bad_manifest = manifest;
        bad_manifest.size = std::numeric_limits<std::uint64_t>::max();
        bad_manifest.chunk_sha256.clear();
        require(!bad_manifest.valid(), "chunk-count arithmetic cannot wrap");
        bad_manifest = manifest;
        bad_manifest.size = 3;
        vanta::package::ResumableTransfer wrong_size(store, root / "staging-size", bad_manifest);
        require(!wrong_size.pump({}).complete(), "existing blob size must match manifest");
        vanta::package::ResumableTransfer existing(store, root / "staging-ok", manifest);
        require(existing.pump({}).complete(), "verified existing blob completes");
        const std::array<std::byte, 5> oversized{};
        require(!store.put(oversized).stored, "enforce put bound");
        {
            std::ofstream corrupt(store.path_for(first.sha256), std::ios::binary | std::ios::trunc);
            corrupt << "bad!";
        }
        require(store.contains(first.sha256), "contains is intentionally existence-only");
        require(!store.read(first.sha256, diagnostic), "read rejects corrupted content");
        vanta::package::ResumableTransfer corrupted(store, root / "staging-bad", manifest);
        require(!corrupted.pump({}).complete(), "corrupt existing blob cannot complete transfer");
        require(!store.put(bytes).stored && !store.put(bytes).already_present, "do not bless corrupt occupant");
        const vanta::package::BlobStore too_small({root, 2});
        require(!too_small.read(first.sha256, diagnostic), "enforce read bound");
        auto opened = vanta::platform::NativeFile::open(root / "ordinary.bin",
            {vanta::platform::FileAccess::read_write, true, true});
        require(opened.succeeded(), "open ordinary file");
        auto file = std::move(opened.value);
        require(file.write(bytes).value == bytes.size() && file.flush_data().succeeded(), "write and flush");
        require(file.size().value == bytes.size() && file.seek(0).succeeded(), "size and seek");
        std::array<std::byte, 4> back{};
        require(file.read(back).value == bytes.size() && back == bytes, "read ordinary file");
        file.close();
        require(!file.valid() && file.read(back).failed(), "closed handle rejects I/O");
        // Only this test-created directory is removed.
        require(std::filesystem::canonical(root).parent_path() == std::filesystem::canonical(argv[1]),
                "cleanup stays inside scratch root");
        std::filesystem::remove_all(root);
        std::cout << "Storage leaf tests passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
