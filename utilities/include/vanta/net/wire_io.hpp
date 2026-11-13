#pragma once

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

// Stable byte digest, little-endian serialization and canonical LEB128 helpers.
// Digests detect corruption; they do not authenticate a peer.
namespace vanta::net::wire {

inline constexpr std::uint64_t kFnvOffset = 14695981039346656037ULL;
inline constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

// FNV-1a over explicit little-endian field bytes, so a digest is the same on
// every platform and independent of struct layout.
class Digest64 {
public:
    constexpr Digest64() noexcept = default;
    explicit constexpr Digest64(std::uint64_t seed) noexcept { mix(seed); }

    constexpr void mix_byte(std::uint8_t value) noexcept {
        state_ ^= value;
        state_ *= kFnvPrime;
    }

    template <typename T>
        requires(std::is_integral_v<T> || std::is_enum_v<T>)
    constexpr void mix(T value) noexcept {
        const auto wide = static_cast<std::uint64_t>(value);
        for (unsigned shift = 0U; shift < 64U; shift += 8U) {
            mix_byte(static_cast<std::uint8_t>((wide >> shift) & 0xFFU));
        }
    }

    constexpr void mix(std::string_view text) noexcept {
        mix(static_cast<std::uint64_t>(text.size()));
        for (const char character : text) mix_byte(static_cast<std::uint8_t>(character));
    }

    void mix(std::span<const std::byte> bytes) noexcept {
        mix(static_cast<std::uint64_t>(bytes.size()));
        for (const std::byte value : bytes) mix_byte(static_cast<std::uint8_t>(value));
    }

    // -0.0 and +0.0 compare equal and must digest equal; NaN payloads are
    // never admitted by the codecs, so the bit pattern is otherwise canonical.
    void mix_float(float value) noexcept {
        mix(static_cast<std::uint32_t>(std::bit_cast<std::uint32_t>(value == 0.0F ? 0.0F : value)));
    }

    // Zero is reserved as "no digest" throughout the engine.
    [[nodiscard]] constexpr std::uint64_t value() const noexcept { return state_ == 0U ? 1U : state_; }

private:
    std::uint64_t state_{kFnvOffset};
};

[[nodiscard]] inline std::uint64_t digest_bytes(std::span<const std::byte> bytes) noexcept {
    Digest64 digest;
    for (const std::byte value : bytes) digest.mix_byte(static_cast<std::uint8_t>(value));
    return digest.value();
}

class ByteWriter {
public:
    explicit ByteWriter(std::vector<std::byte>& output) noexcept : output_(output) {}

    void u8(std::uint8_t value) { output_.push_back(static_cast<std::byte>(value)); }
    void u16(std::uint16_t value) {
        u8(static_cast<std::uint8_t>(value & 0xFFU));
        u8(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    }
    void u32(std::uint32_t value) {
        for (unsigned shift = 0U; shift < 32U; shift += 8U) u8(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
    void u64(std::uint64_t value) {
        for (unsigned shift = 0U; shift < 64U; shift += 8U) u8(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
    // Canonical (minimal-length) unsigned LEB128.
    void varint(std::uint64_t value) {
        while (value >= 0x80U) {
            u8(static_cast<std::uint8_t>((value & 0x7FU) | 0x80U));
            value >>= 7U;
        }
        u8(static_cast<std::uint8_t>(value));
    }
    // Zig-zag signed varint.
    void svarint(std::int64_t value) {
        varint((static_cast<std::uint64_t>(value) << 1U) ^ static_cast<std::uint64_t>(value >> 63));
    }
    // IEEE-754 binary32 little-endian; negative zero is written as zero so a
    // value has exactly one encoding.
    void f32(float value) { u32(std::bit_cast<std::uint32_t>(value == 0.0F ? 0.0F : value)); }
    void bytes(std::span<const std::byte> value) { output_.insert(output_.end(), value.begin(), value.end()); }
    // Length (u8) + bytes; callers have already bounded the text to 255 bytes.
    void text8(std::string_view value) {
        u8(static_cast<std::uint8_t>(value.size()));
        for (const char character : value) u8(static_cast<std::uint8_t>(character));
    }

    [[nodiscard]] std::size_t size() const noexcept { return output_.size(); }

private:
    std::vector<std::byte>& output_;
};

class ByteReader {
public:
    explicit ByteReader(std::span<const std::byte> input) noexcept : input_(input) {}

    [[nodiscard]] bool u8(std::uint8_t& value) noexcept {
        if (remaining() < 1U) return false;
        value = static_cast<std::uint8_t>(input_[offset_++]);
        return true;
    }
    [[nodiscard]] bool u16(std::uint16_t& value) noexcept {
        if (remaining() < 2U) return false;
        value = static_cast<std::uint16_t>(static_cast<std::uint16_t>(static_cast<std::uint8_t>(input_[offset_])) |
                                           static_cast<std::uint16_t>(
                                               static_cast<std::uint16_t>(static_cast<std::uint8_t>(input_[offset_ + 1U]))
                                               << 8U));
        offset_ += 2U;
        return true;
    }
    [[nodiscard]] bool u32(std::uint32_t& value) noexcept {
        if (remaining() < 4U) return false;
        value = 0U;
        for (unsigned shift = 0U; shift < 32U; shift += 8U) {
            value |= static_cast<std::uint32_t>(static_cast<std::uint8_t>(input_[offset_++])) << shift;
        }
        return true;
    }
    [[nodiscard]] bool u64(std::uint64_t& value) noexcept {
        if (remaining() < 8U) return false;
        value = 0U;
        for (unsigned shift = 0U; shift < 64U; shift += 8U) {
            value |= static_cast<std::uint64_t>(static_cast<std::uint8_t>(input_[offset_++])) << shift;
        }
        return true;
    }
    // Rejects truncation, overlong (non-minimal) encodings and 64-bit overflow
    // so a value has exactly one accepted encoding.
    [[nodiscard]] bool varint(std::uint64_t& value) noexcept {
        value = 0U;
        for (unsigned index = 0U; index < 10U; ++index) {
            std::uint8_t byte = 0U;
            if (!u8(byte)) return false;
            const std::uint64_t payload = byte & 0x7FU;
            if (index == 9U && payload > 1U) return false;
            value |= payload << (7U * index);
            if ((byte & 0x80U) == 0U) return index == 0U || payload != 0U;
        }
        return false;
    }
    [[nodiscard]] bool svarint(std::int64_t& value) noexcept {
        std::uint64_t raw = 0U;
        if (!varint(raw)) return false;
        value = static_cast<std::int64_t>((raw >> 1U) ^ (~(raw & 1U) + 1U));
        return true;
    }
    // Rejects non-finite values: the engine never admits NaN or infinity.
    [[nodiscard]] bool f32(float& value) noexcept {
        std::uint32_t bits = 0U;
        if (!u32(bits)) return false;
        value = std::bit_cast<float>(bits);
        return std::isfinite(value) && bits != 0x80000000U;
    }
    [[nodiscard]] bool bytes(std::size_t count, std::span<const std::byte>& value) noexcept {
        if (remaining() < count) return false;
        value = input_.subspan(offset_, count);
        offset_ += count;
        return true;
    }
    [[nodiscard]] bool text8(std::size_t max_bytes, std::string& value) {
        std::uint8_t length = 0U;
        if (!u8(length) || length > max_bytes || remaining() < length) return false;
        value.assign(reinterpret_cast<const char*>(input_.data() + offset_), length);
        offset_ += length;
        return true;
    }

    [[nodiscard]] std::size_t remaining() const noexcept { return input_.size() - offset_; }
    [[nodiscard]] std::size_t position() const noexcept { return offset_; }
    [[nodiscard]] bool at_end() const noexcept { return offset_ == input_.size(); }

private:
    std::span<const std::byte> input_;
    std::size_t offset_{0U};
};

} // namespace vanta::net::wire
