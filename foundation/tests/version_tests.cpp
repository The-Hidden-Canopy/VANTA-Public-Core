#include "vanta/public_core/version.hpp"
#include <iostream>
#include <stdexcept>
#include <string>

using namespace vanta::public_core;
static_assert(release_version.major == VANTA_PUBLIC_CORE_VERSION_MAJOR);
static_assert(release_version.minor == VANTA_PUBLIC_CORE_VERSION_MINOR);
static_assert(release_version.patch == VANTA_PUBLIC_CORE_VERSION_PATCH);
static_assert(ReleaseVersion{0, 9, 9} < ReleaseVersion{1, 0, 0});
static_assert(ReleaseVersion{0, 1, 9} < ReleaseVersion{0, 2, 0});
static_assert(ReleaseVersion{0, 1, 0} < ReleaseVersion{0, 1, 1});
static_assert(noexcept(library_release_version()));
static_assert(noexcept(library_release_version_string()));
int main() {
    const auto text = std::to_string(release_version.major) + "." +
        std::to_string(release_version.minor) + "." + std::to_string(release_version.patch);
    if (release_version_string != text || library_release_version() != release_version ||
        library_release_version_string() != release_version_string) {
        std::cerr << "Header, linked library and release text disagree\n";
        return 1;
    }
    std::cout << "Public core release " << text << ": header and linked library agree\n";
}
