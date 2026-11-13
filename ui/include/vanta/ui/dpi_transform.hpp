#pragma once

#include "vanta/ui/primitives.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace vanta::ui {

[[nodiscard]] inline float dpi_ratio(std::uint32_t dpi) noexcept {
    return static_cast<float>(std::clamp(dpi, 48U, 768U)) / 96.0F;
}

[[nodiscard]] inline float logical_coordinate(float physical, float ratio) noexcept {
    return physical / (std::isfinite(ratio) && ratio > 0.0F ? ratio : 1.0F);
}

[[nodiscard]] inline UiRect physical_rect(UiRect logical, float ratio) noexcept {
    if (!std::isfinite(ratio) || ratio <= 0.0F) ratio = 1.0F;
    return {logical.x * ratio, logical.y * ratio, logical.width * ratio, logical.height * ratio};
}

inline void scale_draw_list(UiDrawList& draw, float ratio) noexcept {
    if (!std::isfinite(ratio) || ratio <= 0.0F) ratio = 1.0F;
    for (auto& vertex : draw.vertices) {
        vertex.position[0] *= ratio;
        vertex.position[1] *= ratio;
    }
    for (auto& batch : draw.batches) {
        batch.clip = physical_rect(batch.clip, ratio);
    }
}

} // namespace vanta::ui
