#include "vanta/public_core/version.hpp"

namespace vanta::public_core {
ReleaseVersion library_release_version() noexcept { return release_version; }
std::string_view library_release_version_string() noexcept { return release_version_string; }
} // namespace vanta::public_core
