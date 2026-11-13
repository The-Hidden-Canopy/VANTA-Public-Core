#include "vanta/core/sha256.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

namespace vanta::core {

namespace {

constexpr std::array<std::uint32_t, 64> kRoundConstants{
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU,
    0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U, 0xd807aa98U, 0x12835b01U,
    0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U,
    0xc19bf174U, 0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
    0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU, 0x983e5152U,
    0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U,
    0x06ca6351U, 0x14292967U, 0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU,
    0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
    0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U,
    0xd6990624U, 0xf40e3585U, 0x106aa070U, 0x19a4c116U, 0x1e376c08U,
    0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU,
    0x682e6ff3U, 0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
    0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U};

[[nodiscard]] constexpr std::uint32_t
rotate_right(std::uint32_t value, std::uint32_t amount) noexcept {
    return (value >> amount) | (value << (32U - amount));
}

[[nodiscard]] constexpr std::uint32_t choose(std::uint32_t x, std::uint32_t y,
                                             std::uint32_t z) noexcept {
    return (x & y) ^ (~x & z);
}

[[nodiscard]] constexpr std::uint32_t majority(std::uint32_t x, std::uint32_t y,
                                               std::uint32_t z) noexcept {
    return (x & y) ^ (x & z) ^ (y & z);
}

[[nodiscard]] constexpr std::uint32_t
big_sigma_zero(std::uint32_t value) noexcept {
    return rotate_right(value, 2U) ^ rotate_right(value, 13U) ^
           rotate_right(value, 22U);
}

[[nodiscard]] constexpr std::uint32_t
big_sigma_one(std::uint32_t value) noexcept {
    return rotate_right(value, 6U) ^ rotate_right(value, 11U) ^
           rotate_right(value, 25U);
}

[[nodiscard]] constexpr std::uint32_t
small_sigma_zero(std::uint32_t value) noexcept {
    return rotate_right(value, 7U) ^ rotate_right(value, 18U) ^ (value >> 3U);
}

[[nodiscard]] constexpr std::uint32_t
small_sigma_one(std::uint32_t value) noexcept {
    return rotate_right(value, 17U) ^ rotate_right(value, 19U) ^ (value >> 10U);
}

[[nodiscard]] constexpr std::uint32_t
read_u32_be(const std::byte *bytes) noexcept {
    return (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[0]))
            << 24U) |
           (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[1]))
            << 16U) |
           (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[2]))
            << 8U) |
           static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[3]));
}

[[nodiscard]] constexpr char hex_digit(std::uint8_t value) noexcept {
    return value < 10U ? static_cast<char>('0' + value)
                       : static_cast<char>('a' + (value - 10U));
}

void compress_block(std::array<std::uint32_t, 8> &state,
                    const std::byte *block) noexcept {
    std::array<std::uint32_t, 64> schedule{};
    for (std::size_t index = 0; index < 16U; ++index) {
        schedule[index] = read_u32_be(block + (index * 4U));
    }
    for (std::size_t index = 16U; index < schedule.size(); ++index) {
        schedule[index] =
            small_sigma_one(schedule[index - 2U]) + schedule[index - 7U] +
            small_sigma_zero(schedule[index - 15U]) + schedule[index - 16U];
    }

    std::uint32_t a = state[0];
    std::uint32_t b = state[1];
    std::uint32_t c = state[2];
    std::uint32_t d = state[3];
    std::uint32_t e = state[4];
    std::uint32_t f = state[5];
    std::uint32_t g = state[6];
    std::uint32_t h = state[7];
    for (std::size_t index = 0; index < kRoundConstants.size(); ++index) {
        const std::uint32_t temporary_one =
            h + big_sigma_one(e) + choose(e, f, g) + kRoundConstants[index] +
            schedule[index];
        const std::uint32_t temporary_two =
            big_sigma_zero(a) + majority(a, b, c);
        h = g;
        g = f;
        f = e;
        e = d + temporary_one;
        d = c;
        c = b;
        b = a;
        a = temporary_one + temporary_two;
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
}

} // namespace

Sha256Builder::Sha256Builder() noexcept
    : state_{0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
             0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U} {}

void Sha256Builder::update(const std::span<const std::byte> bytes) noexcept {
    if (finalized_ || bytes.empty())
        return;
    total_bytes_ += static_cast<std::uint64_t>(bytes.size());
    std::size_t offset = 0U;
    while (offset < bytes.size()) {
        const std::size_t copied =
            std::min(block_.size() - block_size_, bytes.size() - offset);
        std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(offset), copied,
                    block_.begin() + static_cast<std::ptrdiff_t>(block_size_));
        offset += copied;
        block_size_ += copied;
        if (block_size_ == block_.size()) {
            compress_block(state_, block_.data());
            block_size_ = 0U;
        }
    }
}

Sha256Digest Sha256Builder::finish() noexcept {
    if (finalized_)
        return digest_;
    const std::uint64_t bit_count = total_bytes_ * 8U;
    std::fill(block_.begin() + static_cast<std::ptrdiff_t>(block_size_),
              block_.end(), std::byte{0U});
    block_[block_size_] = std::byte{0x80U};
    if (block_size_ >= 56U) {
        compress_block(state_, block_.data());
        block_.fill(std::byte{0U});
    }
    for (std::size_t index = 0U; index < sizeof(bit_count); ++index) {
        block_[block_.size() - 1U - index] = std::byte{
            static_cast<unsigned char>((bit_count >> (index * 8U)) & 0xffU)};
    }
    compress_block(state_, block_.data());
    for (std::size_t index = 0U; index < state_.size(); ++index) {
        digest_[index * 4U] =
            std::byte{static_cast<unsigned char>(state_[index] >> 24U)};
        digest_[index * 4U + 1U] =
            std::byte{static_cast<unsigned char>(state_[index] >> 16U)};
        digest_[index * 4U + 2U] =
            std::byte{static_cast<unsigned char>(state_[index] >> 8U)};
        digest_[index * 4U + 3U] =
            std::byte{static_cast<unsigned char>(state_[index])};
    }
    finalized_ = true;
    return digest_;
}

Sha256Digest sha256(const std::span<const std::byte> bytes) noexcept {
    Sha256Builder builder{};
    builder.update(bytes);
    return builder.finish();
}

std::string sha256_hex(const Sha256Digest &digest) {
    std::string result;
    result.reserve(digest.size() * 2U);
    for (const std::byte byte : digest) {
        const auto value = std::to_integer<std::uint8_t>(byte);
        result.push_back(hex_digit(static_cast<std::uint8_t>(value >> 4U)));
        result.push_back(hex_digit(static_cast<std::uint8_t>(value & 0x0fU)));
    }
    return result;
}

std::string sha256_hex(std::span<const std::byte> bytes) {
    return sha256_hex(sha256(bytes));
}

bool is_sha256_hex(std::string_view text) noexcept {
    if (text.size() != 64U)
        return false;
    for (const char value : text) {
        if (!((value >= '0' && value <= '9') || (value >= 'a' && value <= 'f')))
            return false;
    }
    return true;
}

} // namespace vanta::core
