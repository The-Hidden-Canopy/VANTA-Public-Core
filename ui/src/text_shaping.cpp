#include "vanta/ui/text_shaping.hpp"

#include <algorithm>

namespace vanta::ui {

bool UiFontFallbackList::push_back(UiFontFace face) {
    if (!face.valid() || faces_.size() >= kMaxUiFontFallbackFaces) return false;
    if (std::any_of(faces_.begin(), faces_.end(),
                    [&](const UiFontFace& existing) { return existing.font == face.font; })) {
        return false;
    }
    faces_.push_back(std::move(face));
    return true;
}

bool UiTextShapingOwner::shape(std::span<const TextRun> runs, const UiFontFallbackList& fonts,
                               const TextLayoutConstraints& constraints, TextLayoutResult& output,
                               std::string* error) const {
    const auto fail = [error](std::string_view message) {
        if (error != nullptr) *error = std::string(message);
        return false;
    };
    if (service_ == nullptr) return fail("ui.text_shaping.unavailable");
    if (fonts.empty()) return fail("ui.text_shaping.no_fonts");
    if (!constraints.valid()) return fail("ui.text_shaping.invalid_constraints");
    for (const TextRun& run : runs) {
        if (!run.valid()) return fail("ui.text_shaping.invalid_run");
    }
    return service_->shape(runs, fonts, constraints, output, error);
}

} // namespace vanta::ui
