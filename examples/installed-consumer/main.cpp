#include "vanta/project/json.hpp"
#include "vanta/ui/appearance.hpp"
#include "vanta/ui/primitives.hpp"
#include "vanta/xio/gltf_container.hpp"
#include "vanta/audio/bwf_metadata.hpp"
#include "vanta/image/font_metadata.hpp"
#include <string>
#include <span>
int main() {
    const auto parsed = vanta::project::json::parse("{\"value\":42}");
    if (!parsed.parsed() || parsed.value->find("value")->as_uint64() != 42) return 1;
    if (!vanta::ui::UiRect{0, 0, 10, 10}.contains(5, 5)) return 2;
    std::string json="{\"asset\":{\"version\":\"2.0\"}}";
    vanta::xio::GltfPayload payload; std::string error;
    if (!vanta::xio::unpack_gltf_payload(std::as_bytes(std::span(json)), 1024, payload, error)) return 3;
    if (payload.json != json || payload.embedded_buffer) return 4;
    if (vanta::audio::production::read_bwf_metadata({})) return 5;
    if (vanta::image::FontMetadata::open({}).font) return 6;
    return 0;
}
