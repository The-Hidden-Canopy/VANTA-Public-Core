#include "vanta/xio/usd_layer.hpp"

#include <iostream>
#include <random>
#include <stdexcept>
#include <string>

namespace {
void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

std::string nested_variant(unsigned count) {
    std::string text = "#usda 1.0\ndef Xform \"Root\" {\n";
    for (unsigned i = 0; i < count; ++i) text += "variantSet \"quality\" = { \"one\" {\n";
    text += "double weight = 2\n";
    for (unsigned i = 0; i < count; ++i) text += "} }\n";
    return text + "}\n";
}
}

int main() {
    using namespace vanta::xio;
    try {
        const std::string source = R"USD(#usda 1.0
(
    defaultPrim = "Root"
    upAxis = "Y"
    metersPerUnit = 0.01
    subLayers = [@base.usda@ (offset = 2; scale = 1)]
)
def Xform "Root" (
    prepend references = @model.usda@</Model>
    active = true
    variants = { string quality = "high" }
)
{
    custom string label = "line\nquoted\"text"
    double3 vector = (1, 2, 3)
    float[] weights = [0.25, 0.75]
    double time.timeSamples = { 4: 3, 2: 1 }
    rel target = </Root/Child>
    variantSet "quality" = {
        "high" { double density = 2 }
    }
    def Scope "Child" {}
}
)USD";
        const auto parsed = parse_usda(source, "fixture.usda");
        check(parsed.ok(), "standard authored subset parses");
        check(!parse_usda("#usda 9.0\ndef Xform \"Root\" {}", "version").ok(), "unsupported USDA version rejected");
        check(parse_usda("#usda 1.0\r\ndef Xform \"Root\" {}", "crlf").ok(), "CRLF header accepted");
        const auto* root = parsed.layer->find_root("Root");
        check(root && root->children.size() == 1 && root->variant_sets.size() == 1, "children and variant specs retained");
        check(root->references.prepended.size() == 1 && root->references.prepended[0].asset_path == "model.usda", "asset references remain data");
        check(root->attribute("vector")->default_value.numbers() == std::vector<double>{1,2,3}, "numeric tuple view");
        check(root->attribute("time")->samples[0].time == 2, "time samples sorted");
        check(root->relationship("target")->targets.explicit_items[0] == "/Root/Child", "relationship path data");
        check(parsed.layer->sublayers[0].offset == 2, "sublayer offset parsed");
        const auto roundtrip = parse_usda(write_usda_layer(*parsed.layer), "roundtrip.usda");
        check(roundtrip.ok() && roundtrip.layer->find_root("Root")->attribute("vector")->default_value.numbers() == std::vector<double>{1,2,3}, "supported values survive writer round trip");

        UsdParseLimits limits;
        limits.max_depth = 1;
        check(parse_usda(nested_variant(1), "nested", limits).ok(), "variant at allowed depth accepted");
        check(!parse_usda(nested_variant(2), "nested", limits).ok(), "variant body nesting obeys depth limit");
        check(!parse_usda("#usda 1.0\ndef Xform \"A\" { def Xform \"B\" { def Xform \"C\" {} } }", "depth", limits).ok(), "nested prim depth enforced");
        limits = {};
        limits.max_prims = 1;
        check(!parse_usda(source, "prims", limits).ok(), "prim count enforced");
        limits = {};
        limits.max_properties_per_prim = 1;
        check(!parse_usda(source, "properties", limits).ok(), "property count enforced");
        limits = {};
        limits.max_value_items = 1;
        check(!parse_usda("#usda 1.0\ndef Xform \"A\" { float[] x = [1, 2] }", "items", limits).ok(), "value item count enforced");
        check(!parse_usda("#usda 1.0\n(custom = { float[", "bracket").ok(), "truncated dictionary type bracket returns diagnostic");
        check(!parse_usda("#usda 1.0\n(custom = { float[x = 1 })", "bracket").ok(), "malformed dictionary type bracket rejected");

        // Bounded deterministic parser mutations, not a substitute for fuzzing.
        limits = {.max_bytes=4096, .max_prims=32, .max_depth=8, .max_value_items=128, .max_properties_per_prim=32};
        for (std::size_t i = 0; i < source.size(); ++i) (void)parse_usda(std::string_view(source).substr(0,i), "truncated", limits);
        std::mt19937 random(42);
        for (unsigned n=0; n<2000; ++n) {
            auto mutated = source;
            for (unsigned j=0; j<1+random()%4; ++j) mutated[random()%mutated.size()] = static_cast<char>(random()%128);
            (void)parse_usda(mutated, "mutated", limits);
        }
        std::cout << "USD subset bounds tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
