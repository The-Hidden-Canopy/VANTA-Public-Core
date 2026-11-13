#pragma once

#include "vanta/platform/types.hpp"

#include <memory>
#include <string_view>

namespace vanta::platform {

class Window {
public:
    virtual ~Window() = default;

    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    [[nodiscard]] virtual WindowId id() const noexcept = 0;
    [[nodiscard]] virtual WindowState state() const noexcept = 0;

    virtual void set_title(std::string_view title) = 0;
    virtual void set_cursor(CursorShape shape) noexcept = 0;
    virtual void request_close() noexcept = 0;

    // This is the only platform handle escape hatch. It is intentionally
    // opaque and exists for the graphics backend bridge.
    [[nodiscard]] virtual NativeWindowToken native_token() const noexcept = 0;

protected:
    Window() = default;
};

} // namespace vanta::platform
