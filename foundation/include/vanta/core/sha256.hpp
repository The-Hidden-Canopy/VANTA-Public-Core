#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace vanta::core {

using Sha256Digest = std::array<std::byte, 32>;

class Sha256Builder {
  public:
    Sha256Builder() noexcept;
    void update(std::span<const std::byte> bytes) noexcept;
    [[nodiscard]] Sha256Digest finish() noexcept;

  private:
    std::array<std::uint32_t, 8> state_{};
    std::array<std::byte, 64> block_{};
    std::size_t block_size_{0U};
    std::uint64_t total_bytes_{0U};
    bool finalized_{false};
    Sha256Digest digest_{};
};

[[nodiscard]] Sha256Digest sha256(std::span<const std::byte> bytes) noexcept;
[[nodiscard]] std::string sha256_hex(const Sha256Digest &digest);
[[nodiscard]] std::string sha256_hex(std::span<const std::byte> bytes);
[[nodiscard]] bool is_sha256_hex(std::string_view text) noexcept;

} // namespace vanta::core
