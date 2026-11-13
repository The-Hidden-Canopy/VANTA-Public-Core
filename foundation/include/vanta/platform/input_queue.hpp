#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <utility>
#include <vector>

#include "vanta/platform/types.hpp"

namespace vanta::platform {

inline constexpr std::size_t kDefaultInputEventQueueCapacity = 8192U;
inline constexpr std::size_t kDefaultInputEventQueueByteCapacity = 1024U * 1024U;
inline constexpr std::size_t kDefaultInputEventCriticalReserve = 256U;
inline constexpr std::size_t kDefaultInputEventCriticalByteReserve = 128U * 1024U;

struct InputEventQueueConfig {
    std::size_t max_events{kDefaultInputEventQueueCapacity};
    std::size_t max_bytes{kDefaultInputEventQueueByteCapacity};
    std::size_t critical_event_reserve{kDefaultInputEventCriticalReserve};
    std::size_t critical_byte_reserve{kDefaultInputEventCriticalByteReserve};

    [[nodiscard]] bool valid() const noexcept {
        return max_events > 1U && max_events <= kDefaultInputEventQueueCapacity &&
               max_events <= max_bytes / sizeof(InputEvent) && max_bytes > sizeof(InputEvent) &&
               max_bytes <= kDefaultInputEventQueueByteCapacity && critical_event_reserve > 0U &&
               critical_event_reserve < max_events - 1U && critical_byte_reserve >= sizeof(InputEvent) &&
               critical_byte_reserve < max_bytes - sizeof(InputEvent);
    }
};

// Short, bounded handoff from native callbacks to the owning application loop.
// Ordinary motion cannot consume the slots reserved for releases and lifecycle
// events. If even that reserve fills, take() appends a synthetic blur record so
// consumers can clear held state rather than leave a key or drag stuck.
class InputEventQueue final {
public:
    explicit InputEventQueue(InputEventQueueConfig config = {}) : config_(config), valid_(config.valid()) {
        if (valid_) events_.reserve(config_.max_events);
    }

    [[nodiscard]] bool valid() const noexcept { return valid_; }

    [[nodiscard]] bool push(InputEvent event) noexcept {
        if (!valid_) return reject();
        if (static_cast<std::uint8_t>(event.type) > static_cast<std::uint8_t>(InputEventType::file_drop)) {
            return reject();
        }
        const std::size_t bytes = event_bytes(event);
        if (bytes == std::numeric_limits<std::size_t>::max()) return reject();
        const bool critical = is_critical(event);
        const std::size_t ordinary_event_limit = config_.max_events - config_.critical_event_reserve - 1U;
        const std::size_t ordinary_byte_limit = config_.max_bytes - config_.critical_byte_reserve - sizeof(InputEvent);
        if ((!critical && (ordinary_events_ >= ordinary_event_limit || bytes > ordinary_byte_limit - ordinary_bytes_)) ||
            (critical && (critical_events_ >= config_.critical_event_reserve ||
                          bytes > config_.critical_byte_reserve - critical_bytes_)) ||
            events_.size() >= config_.max_events - 1U || bytes > config_.max_bytes - sizeof(InputEvent) - bytes_) {
            return reject();
        }
        if (next_sequence_ == 0U || next_sequence_ == std::numeric_limits<std::uint64_t>::max()) return reject();
        const std::uint64_t now = now_nanoseconds();
        if (event.timestamp == 0U) event.timestamp = now;
        if (event.timestamp < last_timestamp_ || event.timestamp > now) return reject();
        event.sequence = next_sequence_;
        const std::uint64_t captured_at = event.timestamp;
        try {
            events_.push_back(std::move(event));
        } catch (...) {
            return reject();
        }
        ++next_sequence_;
        last_timestamp_ = captured_at;
        bytes_ += bytes;
        if (critical) {
            ++critical_events_;
            critical_bytes_ += bytes;
        } else {
            ++ordinary_events_;
            ordinary_bytes_ += bytes;
        }
        return true;
    }

    [[nodiscard]] std::vector<InputEvent> take() {
        std::vector<InputEvent> result;
        result.reserve(events_.size() + (reset_required_ ? 1U : 0U));
        for (InputEvent& event : events_) result.push_back(std::move(event));
        events_.clear();
        bytes_ = 0U;
        ordinary_events_ = 0U;
        ordinary_bytes_ = 0U;
        critical_events_ = 0U;
        critical_bytes_ = 0U;
        if (reset_required_) {
            InputEvent reset{};
            reset.timestamp = std::max(now_nanoseconds(), last_timestamp_);
            reset.type = InputEventType::window_blur;
            reset.sequence = next_sequence_;
            if (next_sequence_ != std::numeric_limits<std::uint64_t>::max()) ++next_sequence_;
            result.push_back(std::move(reset));
            last_timestamp_ = result.back().timestamp;
        }
        return result;
    }

    void clear() noexcept {
        events_.clear();
        bytes_ = 0U;
        ordinary_events_ = 0U;
        ordinary_bytes_ = 0U;
        critical_events_ = 0U;
        critical_bytes_ = 0U;
        overflowed_ = false;
        reset_required_ = false;
        dropped_events_ = 0U;
    }

    [[nodiscard]] bool overflowed() const noexcept { return overflowed_; }
    [[nodiscard]] bool reset_required() const noexcept { return reset_required_; }
    [[nodiscard]] std::size_t size() const noexcept { return events_.size(); }
    [[nodiscard]] std::size_t bytes() const noexcept { return bytes_; }
    [[nodiscard]] std::size_t dropped_events() const noexcept { return dropped_events_; }

private:
    [[nodiscard]] static std::uint64_t now_nanoseconds() noexcept {
        const auto now = std::chrono::steady_clock::now().time_since_epoch();
        return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
    }

    [[nodiscard]] static std::size_t event_bytes(const InputEvent& event) noexcept {
        std::size_t result = sizeof(InputEvent);
        if (const auto* drop = std::get_if<FileDropInput>(&event.payload); drop != nullptr) {
            if (drop->paths.size() > 256U) return std::numeric_limits<std::size_t>::max();
            for (const std::filesystem::path& path : drop->paths) {
                const std::size_t chars = path.native().size();
                if (sizeof(std::filesystem::path) > std::numeric_limits<std::size_t>::max() - result) {
                    return std::numeric_limits<std::size_t>::max();
                }
                result += sizeof(std::filesystem::path);
                if (chars > (std::numeric_limits<std::size_t>::max() - result) /
                                sizeof(std::filesystem::path::value_type)) {
                    return std::numeric_limits<std::size_t>::max();
                }
                result += chars * sizeof(std::filesystem::path::value_type);
                if (result > kDefaultInputEventQueueByteCapacity) return std::numeric_limits<std::size_t>::max();
            }
        }
        return result;
    }

    [[nodiscard]] static bool is_critical(const InputEvent& event) noexcept {
        switch (event.type) {
        case InputEventType::key_up:
        case InputEventType::pointer_up:
        case InputEventType::pointer_capture_lost:
        case InputEventType::window_focus:
        case InputEventType::window_blur:
        case InputEventType::window_resize:
        case InputEventType::window_dpi_changed:
        case InputEventType::gamepad_disconnected:
            return true;
        case InputEventType::gamepad_button: {
            const auto* input = std::get_if<GamepadInput>(&event.payload);
            return input != nullptr && !input->pressed;
        }
        default: return false;
        }
    }

    [[nodiscard]] bool reject() noexcept {
        overflowed_ = true;
        reset_required_ = true;
        if (dropped_events_ < std::numeric_limits<std::size_t>::max()) ++dropped_events_;
        return false;
    }

    InputEventQueueConfig config_{};
    bool valid_{false};
    std::vector<InputEvent> events_{};
    std::size_t bytes_{0U};
    std::size_t ordinary_events_{0U};
    std::size_t ordinary_bytes_{0U};
    std::size_t critical_events_{0U};
    std::size_t critical_bytes_{0U};
    std::size_t dropped_events_{0U};
    std::uint64_t next_sequence_{1U};
    std::uint64_t last_timestamp_{0U};
    bool overflowed_{false};
    bool reset_required_{false};
};

} // namespace vanta::platform
