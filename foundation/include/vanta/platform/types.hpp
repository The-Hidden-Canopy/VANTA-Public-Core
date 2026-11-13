#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <variant>
#include <vector>

namespace vanta::platform {

using WindowId = std::uint64_t;
using DeviceId = std::uint64_t;
using InputTimestamp = std::uint64_t;

struct WindowExtent {
    std::uint32_t width{0};
    std::uint32_t height{0};

    friend constexpr bool operator==(const WindowExtent&, const WindowExtent&) noexcept = default;
};

struct WindowState {
    WindowExtent logical_extent{};
    WindowExtent pixel_extent{};
    float dpi_scale{1.0F};
    bool focused{false};
    bool minimized{false};
    bool visible{false};
    bool close_requested{false};
};

// The platform layer may expose the token required by a graphics backend, but
// the token has no meaning to engine/editor code. A Vulkan adapter may
// translate it to HWND on Windows without leaking HWND into public contracts.
struct NativeWindowToken {
    void* value{nullptr};

    [[nodiscard]] bool valid() const noexcept { return value != nullptr; }
    friend constexpr bool operator==(const NativeWindowToken&, const NativeWindowToken&) noexcept = default;
};

enum class CursorShape : std::uint8_t {
    arrow,
    hand,
    text,
    crosshair,
    resize_horizontal,
    resize_vertical,
};

enum class InputEventType : std::uint8_t {
    key_down,
    key_up,
    text_input,
    pointer_move,
    pointer_down,
    pointer_up,
    pointer_wheel,
    pointer_enter,
    pointer_leave,
    pointer_capture_lost,
    gamepad_connected,
    gamepad_disconnected,
    gamepad_button,
    gamepad_axis,
    window_focus,
    window_blur,
    window_resize,
    window_dpi_changed,
    file_drop,
};

using ModifierMask = std::uint32_t;
inline constexpr ModifierMask modifier_shift = 1U << 0U;
inline constexpr ModifierMask modifier_control = 1U << 1U;
inline constexpr ModifierMask modifier_alt = 1U << 2U;
inline constexpr ModifierMask modifier_super = 1U << 3U;

struct KeyInput {
    std::uint32_t virtual_key{0};
    std::uint32_t physical_key{0};
    bool repeat{false};
};

struct PointerInput {
    float x{0.0F};
    float y{0.0F};
    float delta_x{0.0F};
    float delta_y{0.0F};
    std::uint32_t button{0};
    bool double_click{false};
};

struct WheelInput {
    float x{0.0F};
    float y{0.0F};
    float delta{0.0F};
};

struct TextInput {
    char32_t codepoint{0};
};

struct WindowInput {
    WindowExtent logical_extent{};
    WindowExtent pixel_extent{};
    float dpi_scale{1.0F};
};

struct FileDropInput {
    std::vector<std::filesystem::path> paths{};
};

struct GamepadInput {
    std::uint32_t control{0};
    float value{0.0F};
    bool pressed{false};
};

using InputPayload = std::variant<std::monostate, KeyInput, PointerInput, WheelInput, TextInput, WindowInput,
                                  FileDropInput, GamepadInput>;

struct InputEvent {
    InputTimestamp timestamp{0};
    WindowId window{0};
    DeviceId device{0};
    InputEventType type{InputEventType::window_focus};
    ModifierMask modifiers{0};
    InputPayload payload{};
    // Monotonic within the owning native input queue. Sequence is assigned at
    // collection time, before mapping or tick admission.
    std::uint64_t sequence{0};
};

struct ApplicationConfig {
    std::string application_name{"Application"};
};

struct WindowDescription {
    std::string title{"Window"};
    WindowExtent extent{1280, 800};
    bool visible{true};
};

enum class ErrorCode : std::uint8_t {
    success,
    invalid_argument,
    unavailable,
    unsupported,
    io_error,
    closed,
};

struct Result {
    ErrorCode code{ErrorCode::success};
    std::string message{};

    [[nodiscard]] bool succeeded() const noexcept { return code == ErrorCode::success; }
    [[nodiscard]] bool failed() const noexcept { return !succeeded(); }
};

template <typename Value>
struct ResultValue {
    Result result{};
    Value value{};

    [[nodiscard]] bool succeeded() const noexcept { return result.succeeded(); }
    [[nodiscard]] bool failed() const noexcept { return result.failed(); }
};

} // namespace vanta::platform
