#include "vanta/language/buffer_leases.hpp"
#include "vanta/language/canonical_values.hpp"
#include "vanta/language/runtime_language.hpp"

#include <array>
#include <iostream>
#include <limits>
#include <stdexcept>

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

int main() {
    try {
        using namespace vanta::language;
        const auto id = EntityIdValue::from_core({12U, 7U});
        require(id.valid() && from_c(to_c(id)).packed() == id.packed(), "plain entity conversion");
        require(!EntityIdValue{}.valid(), "default entity invalid");
        require(finite_vec3({1, 2, 3}) && !finite_vec3({0, 0, std::numeric_limits<float>::infinity()}), "finite vector check");
        BufferLeaseRegistry registry;
        const std::array<std::uint8_t, 4> bytes{1, 2, 3, 4};
        require(registry.acquire(bytes, {0, 4, 4, 9, true}) == 0, "schema zero rejected");
        require(registry.acquire(bytes, {1, 4, 3, 9, true}) == 0, "nonpower alignment rejected");
        require(registry.acquire(bytes, {1, 4, 4, 9, false}) == 0, "writable request rejected");
        const auto lease = registry.acquire(bytes, {1, 4, 4, 9, true});
        require(lease && registry.size() == 1, "own byte copy");
        require(registry.view(lease).valid() && registry.view(lease).bytes[2] == 3, "view existing bytes");
        // Do not retain a view across release or race view use with release.
        require(registry.release(lease) && !registry.release(lease) && registry.size() == 0, "release handle");
        require(!registry.view(lease).valid(), "released handle invalid");
        RuntimeLanguage language{};
        require(parse_runtime_language("rust", language) && language == RuntimeLanguage::rust, "parse enum");
        require(!parse_runtime_language("unknown", language) && language == RuntimeLanguage::rust, "unknown enum rejected");
        require(std::string_view(to_string(RuntimeLanguage::python)) == "python", "enum display");
        std::cout << "Language leaf tests passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
