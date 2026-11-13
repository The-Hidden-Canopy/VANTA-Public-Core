#include "vanta/xio/usd_layer.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

void test_parse_and_round_trip() {
    const std::string source = "#usda 1.0\ndef Xform \"World\" {\n    double3 xformOp:translate = (1, 2, 3)\n}\n";
    const auto parsed = vanta::xio::parse_usda(source, "fixture.usda");
    require(parsed.ok(), "valid USDA layer parses");
    require(parsed.layer->identifier == "fixture.usda" && parsed.layer->prim_count == 1U &&
                parsed.layer->find_root("World") != nullptr,
            "parsed layer retains source identity and root prim");
    const auto reparsed = vanta::xio::parse_usda(vanta::xio::write_usda_layer(*parsed.layer), "roundtrip.usda");
    require(reparsed.ok() && reparsed.layer->prim_count == parsed.layer->prim_count,
            "writer output reparses without losing prim count");
}

void test_adversarial_bounds_and_malformed_input() {
    const std::string source = "#usda 1.0\ndef Xform \"World\" {}\n";
    const auto too_large = vanta::xio::parse_usda(source, "large.usda", {.max_bytes = source.size() - 1U});
    require(!too_large.ok() && too_large.error.find("byte limit") != std::string::npos,
            "byte limit rejects oversized source before parsing");
    const auto malformed = vanta::xio::parse_usda("#usda 1.0\ndef Xform \"World\" {", "broken.usda");
    require(!malformed.ok() && malformed.line > 0U,
            "truncated syntax fails with a source line diagnostic");
}
}

int main() {
    try {
        test_parse_and_round_trip();
        test_adversarial_bounds_and_malformed_input();
    } catch (const std::exception& error) {
        std::cerr << "USD layer tests failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "USD layer tests passed\n";
    return 0;
}
