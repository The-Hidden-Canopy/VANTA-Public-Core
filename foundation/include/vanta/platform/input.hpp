#pragma once

#include "vanta/platform/types.hpp"

namespace vanta::platform {

// InputEvent is deliberately data-only. UI and authoring code may interpret
// it, but the platform layer never translates it into an authoritative world
// mutation or command on its own.
[[nodiscard]] constexpr bool is_pointer_event(InputEventType type) noexcept {
    switch (type) {
    case InputEventType::pointer_move:
    case InputEventType::pointer_down:
    case InputEventType::pointer_up:
    case InputEventType::pointer_wheel:
    case InputEventType::pointer_enter:
    case InputEventType::pointer_leave:
    case InputEventType::pointer_capture_lost:
        return true;
    default:
        return false;
    }
}

[[nodiscard]] constexpr bool is_key_event(InputEventType type) noexcept {
    return type == InputEventType::key_down || type == InputEventType::key_up;
}

} // namespace vanta::platform
