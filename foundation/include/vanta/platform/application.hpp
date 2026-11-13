#pragma once

#include "vanta/platform/types.hpp"
#include "vanta/platform/window.hpp"

#include <memory>
#include <vector>

namespace vanta::platform {

class Application {
public:
    virtual ~Application() = default;

    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    [[nodiscard]] static ResultValue<std::unique_ptr<Application>> create(
        const ApplicationConfig& config = {});

    [[nodiscard]] virtual ResultValue<std::unique_ptr<Window>> create_window(
        const WindowDescription& description) = 0;
    // Pumps only platform messages; application state remains caller-owned.
    [[nodiscard]] virtual bool pump_events() noexcept = 0;
    [[nodiscard]] virtual std::vector<InputEvent> drain_input() = 0;
    virtual void request_exit() noexcept = 0;
    [[nodiscard]] virtual bool exit_requested() const noexcept = 0;

protected:
    Application() = default;
};

} // namespace vanta::platform
