#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vanta::package {

struct BlobStoreOptions {
    std::filesystem::path root{};
    std::size_t max_blob_bytes{512U * 1024U * 1024U};
};

struct BlobWriteResult {
    bool stored{false};
    bool already_present{false};
    std::string sha256{};
    std::uint64_t bytes{0};
    std::string diagnostic{};
};

class BlobStore {
public:
    explicit BlobStore(BlobStoreOptions options);

    [[nodiscard]] BlobWriteResult put(std::span<const std::byte> bytes) const;
    [[nodiscard]] std::optional<std::vector<std::byte>> read(std::string_view sha256,
                                                               std::string& diagnostic) const;
    [[nodiscard]] bool contains(std::string_view sha256) const noexcept;
    [[nodiscard]] std::filesystem::path path_for(std::string_view sha256) const;

private:
    BlobStoreOptions options_{};
};

} // namespace vanta::package
