#include "vanta/platform/application.hpp"

namespace vanta::platform {

namespace detail {
[[nodiscard]] ResultValue<std::unique_ptr<Application>> create_native_application(
    const ApplicationConfig& config);
} // namespace detail

ResultValue<std::unique_ptr<Application>> Application::create(const ApplicationConfig& config) {
    return detail::create_native_application(config);
}

#if !defined(_WIN32)
ResultValue<std::unique_ptr<Application>> detail::create_native_application(const ApplicationConfig&) {
    return {{ErrorCode::unsupported, "Platform application has no backend on this host"}, {}};
}
#endif

} // namespace vanta::platform
