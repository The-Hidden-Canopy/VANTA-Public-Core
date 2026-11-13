#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vanta::core {

inline constexpr std::size_t kMaxByteBlobBytes = 16U * 1024U * 1024U;

[[nodiscard]] constexpr std::uint64_t fnv1a64(std::span<const std::uint8_t> bytes,
                                              std::uint64_t seed = 0xcbf29ce484222325ULL) noexcept {
    std::uint64_t h = seed;
    for (const auto b : bytes) {
        h ^= b;
        h *= 0x100000001b3ULL;
    }
    return h;
}

// Little-endian append-only writer with stable byte order across hosts.
class ByteWriter {
public:
    void u8(std::uint8_t v) { data_.push_back(v); }
    void u16(std::uint16_t v) {
        u8(static_cast<std::uint8_t>(v & 0xFFU));
        u8(static_cast<std::uint8_t>(v >> 8U));
    }
    void u32(std::uint32_t v) {
        u16(static_cast<std::uint16_t>(v & 0xFFFFU));
        u16(static_cast<std::uint16_t>(v >> 16U));
    }
    void u64(std::uint64_t v) {
        u32(static_cast<std::uint32_t>(v & 0xFFFFFFFFULL));
        u32(static_cast<std::uint32_t>(v >> 32U));
    }
    void boolean(bool v) { u8(v ? 1U : 0U); }
    void blob(std::span<const std::uint8_t> bytes) {
        u32(static_cast<std::uint32_t>(bytes.size()));
        data_.insert(data_.end(), bytes.begin(), bytes.end());
    }
    void text(std::string_view s) {
        u32(static_cast<std::uint32_t>(s.size()));
        data_.insert(data_.end(), s.begin(), s.end());
    }
    [[nodiscard]] const std::vector<std::uint8_t>& bytes() const noexcept { return data_; }
    [[nodiscard]] std::vector<std::uint8_t> take() noexcept { return std::move(data_); }

private:
    std::vector<std::uint8_t> data_;
};

// Bounds-checked reader. Any over-read latches `ok() == false` and returns
// zeros; callers check ok() once at the end of a decode.
class ByteReader {
public:
    explicit ByteReader(std::span<const std::uint8_t> bytes) noexcept : bytes_(bytes) {}

    [[nodiscard]] bool ok() const noexcept { return ok_; }
    [[nodiscard]] bool at_end() const noexcept { return pos_ == bytes_.size(); }
    [[nodiscard]] bool peek_u32(std::uint32_t& value) const noexcept {
        if (bytes_.size() - pos_ < 4U) return false;
        value = static_cast<std::uint32_t>(bytes_[pos_]) |
                (static_cast<std::uint32_t>(bytes_[pos_ + 1U]) << 8U) |
                (static_cast<std::uint32_t>(bytes_[pos_ + 2U]) << 16U) |
                (static_cast<std::uint32_t>(bytes_[pos_ + 3U]) << 24U);
        return true;
    }

    std::uint8_t u8() noexcept {
        if (pos_ >= bytes_.size()) {
            ok_ = false;
            return 0U;
        }
        return bytes_[pos_++];
    }
    std::uint16_t u16() noexcept {
        const auto lo = u8();
        const auto hi = u8();
        return static_cast<std::uint16_t>(lo | (hi << 8U));
    }
    std::uint32_t u32() noexcept {
        const auto lo = u16();
        const auto hi = u16();
        return static_cast<std::uint32_t>(lo) | (static_cast<std::uint32_t>(hi) << 16U);
    }
    std::uint64_t u64() noexcept {
        const auto lo = u32();
        const auto hi = u32();
        return static_cast<std::uint64_t>(lo) | (static_cast<std::uint64_t>(hi) << 32U);
    }
    bool boolean() noexcept {
        const auto v = u8();
        if (v > 1U) ok_ = false;
        return v == 1U;
    }
    std::vector<std::uint8_t> blob(std::size_t max_bytes = kMaxByteBlobBytes) {
        const auto n = u32();
        if (n > max_bytes || n > bytes_.size() - pos_) {
            ok_ = false;
            return {};
        }
        std::vector<std::uint8_t> out(bytes_.begin() + static_cast<std::ptrdiff_t>(pos_),
                                      bytes_.begin() + static_cast<std::ptrdiff_t>(pos_ + n));
        pos_ += n;
        return out;
    }
    std::span<const std::uint8_t> view_blob(std::size_t max_bytes = kMaxByteBlobBytes) noexcept {
        const auto n = u32();
        if (!ok_ || n > max_bytes || n > bytes_.size() - pos_) {
            ok_ = false;
            return {};
        }
        const auto result = bytes_.subspan(pos_, n);
        pos_ += n;
        return result;
    }
    std::string text(std::size_t max_bytes = 256U) {
        const auto raw = blob(max_bytes);
        return std::string(raw.begin(), raw.end());
    }

private:
    std::span<const std::uint8_t> bytes_;
    std::size_t pos_{0U};
    bool ok_{true};
};

}  // namespace vanta::core
