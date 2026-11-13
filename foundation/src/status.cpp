#include "vanta/core/status.hpp"

namespace vanta::core {
std::string_view to_string(StatusFamily family) noexcept {
    switch (family) {
    case StatusFamily::none: return "none";
    case StatusFamily::core: return "core";
    case StatusFamily::capability: return "capability";
    case StatusFamily::service: return "service";
    case StatusFamily::world: return "world";
    case StatusFamily::rhi: return "rhi";
    case StatusFamily::render: return "render";
    case StatusFamily::physics: return "physics";
    case StatusFamily::animation: return "animation";
    case StatusFamily::audio: return "audio";
    case StatusFamily::network: return "network";
    case StatusFamily::navigation: return "navigation";
    case StatusFamily::gameplay: return "gameplay";
    case StatusFamily::scripting: return "scripting";
    case StatusFamily::assets: return "assets";
    case StatusFamily::package: return "package";
    case StatusFamily::plugin: return "plugin";
    case StatusFamily::ml: return "ml";
    case StatusFamily::persistence: return "persistence";
    case StatusFamily::platform: return "platform";
    }
    return "unknown";
}

std::string_view to_string(StatusCode code) noexcept {
    switch (code) {
    case StatusCode::ok: return "ok";
    case StatusCode::invalid_argument: return "invalid_argument";
    case StatusCode::not_found: return "not_found";
    case StatusCode::stale_handle: return "stale_handle";
    case StatusCode::capacity_exhausted: return "capacity_exhausted";
    case StatusCode::unavailable: return "unavailable";
    case StatusCode::not_compiled: return "not_compiled";
    case StatusCode::disabled: return "disabled";
    case StatusCode::dependency_missing: return "dependency_missing";
    case StatusCode::dependency_cycle: return "dependency_cycle";
    case StatusCode::layering_violation: return "layering_violation";
    case StatusCode::version_mismatch: return "version_mismatch";
    case StatusCode::corrupt_data: return "corrupt_data";
    case StatusCode::device_lost: return "device_lost";
    case StatusCode::out_of_memory: return "out_of_memory";
    case StatusCode::timeout: return "timeout";
    case StatusCode::denied: return "denied";
    case StatusCode::conflict: return "conflict";
    case StatusCode::internal: return "internal";
    }
    return "unknown";
}

std::string describe(const Status& status) {
    std::string out{to_string(status.family)};
    out += '.';
    out += to_string(status.code);
    if (!status.message.empty()) {
        out += ": ";
        out += status.message;
    }
    return out;
}

} // namespace vanta::core
