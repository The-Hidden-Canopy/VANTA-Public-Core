#pragma once

#include "vanta/ui/primitives.hpp"
#include <cstdint>
#include <limits>

namespace vanta::ui {

inline void translate_node(UiNode& node, float dx, float dy) noexcept {
    node.bounds.x += dx; node.bounds.y += dy;
    if (node.has_clip_bounds) { node.clip_bounds.x += dx; node.clip_bounds.y += dy; }
    for (auto& child : node.children) translate_node(child, dx, dy);
}

// Translate only the supplied frame. The caller controls the coordinate space.
inline void translate_frame(UiFrame& frame, float dx, float dy) noexcept {
    for (auto& vertex : frame.draw.vertices) { vertex.position[0] += dx; vertex.position[1] += dy; }
    for (auto& batch : frame.draw.batches) { batch.clip.x += dx; batch.clip.y += dy; }
    translate_node(frame.tree.root, dx, dy);
}

[[nodiscard]] inline bool append_draw_list(UiDrawList& destination,
                                                   const UiDrawList& source) {
    if (&destination == &source) return false; // Do not invalidate a source iterator.
    constexpr auto maximum = std::numeric_limits<std::uint32_t>::max();
    if (destination.vertices.size() > maximum || destination.indices.size() > maximum ||
        source.vertices.size() > maximum - destination.vertices.size() ||
        source.indices.size() > maximum - destination.indices.size()) return false;
    const auto vertex_base = static_cast<std::uint32_t>(destination.vertices.size());
    const auto index_base = static_cast<std::uint32_t>(destination.indices.size());
    for (const auto index : source.indices) if (index >= source.vertices.size()) return false;
    for (const auto& batch : source.batches)
        if (batch.first_index > source.indices.size() ||
            batch.index_count > source.indices.size() - batch.first_index) return false;
    destination.vertices.reserve(destination.vertices.size() + source.vertices.size());
    destination.indices.reserve(destination.indices.size() + source.indices.size());
    destination.batches.reserve(destination.batches.size() + source.batches.size());
    destination.vertices.insert(destination.vertices.end(), source.vertices.begin(), source.vertices.end());
    for (const auto index : source.indices) destination.indices.push_back(index + vertex_base);
    for (auto batch : source.batches) { batch.first_index += index_base; destination.batches.push_back(batch); }
    return true;
}

} // namespace vanta::ui
