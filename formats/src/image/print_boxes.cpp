#include "vanta/image/print_boxes.hpp"

#include <algorithm>
#include <cmath>

namespace vanta::image {

namespace {

ImageDiagnosticV1 diag(FailureClass c, std::string m, std::string field = {}) {
    ImageDiagnosticV1 d{c, std::move(m), std::nullopt, std::nullopt, false};
    if (!field.empty()) d.offending_field = std::move(field);
    return d;
}

bool nonneg(const Insets& i) { return i.left.units >= 0 && i.bottom.units >= 0 && i.right.units >= 0 && i.top.units >= 0; }
bool sane(const Insets& i) {
    return i.left.units <= kMaxPageLength && i.bottom.units <= kMaxPageLength && i.right.units <= kMaxPageLength && i.top.units <= kMaxPageLength;
}
bool inside(const PageBox& outer, const PageBox& inner) {
    return inner.x0.units >= outer.x0.units && inner.y0.units >= outer.y0.units && inner.x1.units <= outer.x1.units && inner.y1.units <= outer.y1.units;
}

} // namespace

PageBoxes build_boxes(const PrintPageSpec& s) {
    PageBoxes b;
    const auto refuse = [&](std::string why, std::string field) {
        b.status = ImageStatusV1::rejected;
        b.diagnostics.push_back(diag(FailureClass::invalid_input, std::move(why), std::move(field)));
        return b;
    };
    if (s.trim_width.units <= 0 || s.trim_height.units <= 0) return refuse("the trim size must be positive", "trim");
    if (s.trim_width.units > kMaxPageLength || s.trim_height.units > kMaxPageLength) return refuse("the trim size is larger than 5 m", "trim");
    if (!nonneg(s.bleed) || !nonneg(s.slug) || !nonneg(s.safety)) return refuse("bleed, slug and safety insets cannot be negative", "insets");
    if (!sane(s.bleed) || !sane(s.slug) || !sane(s.safety)) return refuse("an inset is larger than 5 m", "insets");
    if (s.safety.left.units + s.safety.right.units >= s.trim_width.units || s.safety.bottom.units + s.safety.top.units >= s.trim_height.units)
        return refuse("the safety insets leave no safe area inside the trim", "safety");
    if (s.mark_length.units <= 0 || s.mark_offset.units < 0 || s.mark_weight.units <= 0) return refuse("mark length and weight must be positive and the offset non-negative", "marks");

    if (s.mark_length.units > kMaxPageLength || s.mark_offset.units > kMaxPageLength || s.mark_weight.units > kMaxPageLength)
        return refuse("a mark dimension is larger than 5 m", "marks");

    // Origin: media lower-left. Trim sits after slug + bleed on the left/bottom.
    const std::int64_t left = s.slug.left.units + s.bleed.left.units, bottom = s.slug.bottom.units + s.bleed.bottom.units;
    b.trim = {{left}, {bottom}, {left + s.trim_width.units}, {bottom + s.trim_height.units}};
    b.bleed = {{b.trim.x0.units - s.bleed.left.units}, {b.trim.y0.units - s.bleed.bottom.units}, {b.trim.x1.units + s.bleed.right.units}, {b.trim.y1.units + s.bleed.top.units}};
    b.media = {{b.bleed.x0.units - s.slug.left.units}, {b.bleed.y0.units - s.slug.bottom.units}, {b.bleed.x1.units + s.slug.right.units}, {b.bleed.y1.units + s.slug.top.units}};
    b.safe = {{b.trim.x0.units + s.safety.left.units}, {b.trim.y0.units + s.safety.bottom.units}, {b.trim.x1.units - s.safety.right.units}, {b.trim.y1.units - s.safety.top.units}};
    if (b.media.width().units > kMaxPageLength * 3 || b.media.height().units > kMaxPageLength * 3) return refuse("the media box would be too large", "media");
    b.mark_weight = s.mark_weight;

    if (s.crop_marks) {
        const auto need = [&](std::int64_t slug_side, std::int64_t bleed_side, const char* side) {
            if (s.mark_offset.units < bleed_side) { refuse(std::string("the mark offset is smaller than the ") + side + " bleed, so the marks would print inside the bleed", "marks"); return false; }
            if (slug_side < s.mark_offset.units + s.mark_length.units - bleed_side) { refuse(std::string("the ") + side + " slug is too small for the crop marks (needs offset + length beyond the bleed)", "slug"); return false; }
            return true;
        };
        if (!need(s.slug.left.units, s.bleed.left.units, "left") || !need(s.slug.right.units, s.bleed.right.units, "right") ||
            !need(s.slug.bottom.units, s.bleed.bottom.units, "bottom") || !need(s.slug.top.units, s.bleed.top.units, "top")) {
            b.crop_lines.clear();
            return b;
        }
        const std::int64_t off = s.mark_offset.units, len = s.mark_length.units;
        const std::int64_t tx0 = b.trim.x0.units, ty0 = b.trim.y0.units, tx1 = b.trim.x1.units, ty1 = b.trim.y1.units;
        // Horizontal marks at the four trim heights, vertical marks at the four trim widths; each starts `off` away from the trim edge.
        for (const std::int64_t y : {ty0, ty1}) {
            b.crop_lines.push_back({{tx0 - off - len}, {y}, {tx0 - off}, {y}});
            b.crop_lines.push_back({{tx1 + off}, {y}, {tx1 + off + len}, {y}});
        }
        for (const std::int64_t x : {tx0, tx1}) {
            b.crop_lines.push_back({{x}, {ty0 - off - len}, {x}, {ty0 - off}});
            b.crop_lines.push_back({{x}, {ty1 + off}, {x}, {ty1 + off + len}});
        }
    }
    if (s.registration_marks) {
        const std::int64_t min_slug = std::min({s.slug.left.units, s.slug.right.units, s.slug.bottom.units, s.slug.top.units});
        if (min_slug < Length::mm_milli(5000).units) return refuse("the slug is too small to hold registration marks (needs at least 5 mm on every side)", "slug");
        const std::int64_t r = Length::mm_milli(2000).units; // 4 mm targets
        const std::int64_t cx = (b.trim.x0.units + b.trim.x1.units) / 2, cy = (b.trim.y0.units + b.trim.y1.units) / 2;
        b.registration.push_back({{cx}, {b.media.y0.units + s.slug.bottom.units / 2}, {r}});
        b.registration.push_back({{cx}, {b.media.y1.units - s.slug.top.units / 2}, {r}});
        b.registration.push_back({{b.media.x0.units + s.slug.left.units / 2}, {cy}, {r}});
        b.registration.push_back({{b.media.x1.units - s.slug.right.units / 2}, {cy}, {r}});
    }
    b.status = ImageStatusV1::accepted;
    return b;
}

std::vector<PreflightFinding> check_content(const PageBoxes& boxes, const std::vector<ContentItem>& items) {
    std::vector<PreflightFinding> out;
    if (boxes.status != ImageStatusV1::accepted) {
        out.push_back({"", "the page boxes were not accepted; nothing can be checked", true});
        return out;
    }
    for (const auto& it : items) {
        const PageBox& b = it.box;
        if (b.x1.units <= b.x0.units || b.y1.units <= b.y0.units) { out.push_back({it.id, "the item has an empty or inverted box", true}); continue; }
        if (!inside(boxes.media, b)) out.push_back({it.id, "the item extends past the media box and will be cut off", true});
        if ((it.kind == ContentKind::text || it.kind == ContentKind::vital) && !inside(boxes.safe, b))
            out.push_back({it.id, std::string(it.kind == ContentKind::text ? "text" : "a vital graphic") + " is outside the safety margin and may be trimmed", false});
        if (it.kind == ContentKind::background && !inside(b, boxes.bleed)) out.push_back({it.id, "the background does not reach the bleed edge; a white sliver may show after trimming", false});
    }
    return out;
}

std::vector<ResolutionFinding> check_resolution(const std::vector<PlacedImage>& images, double minimum_dpi) {
    std::vector<ResolutionFinding> out;
    const bool valid_minimum = std::isfinite(minimum_dpi) && minimum_dpi > 0;
    for (const auto& im : images) {
        ResolutionFinding f;
        f.id = im.id;
        if (!valid_minimum) {
            f.message = "minimum dpi must be finite and positive";
            f.below_minimum = true;
            out.push_back(std::move(f));
            continue;
        }
        if (im.placed_width.units <= 0 || im.placed_height.units <= 0 || im.pixel_width == 0 || im.pixel_height == 0) {
            f.message = "the image has no size to measure";
            f.below_minimum = true;
            out.push_back(std::move(f));
            continue;
        }
        const double dx = im.pixel_width / im.placed_width.inches(), dy = im.pixel_height / im.placed_height.inches();
        f.effective_dpi = std::min(dx, dy);
        f.below_minimum = f.effective_dpi < minimum_dpi * 0.995; // 0.5 % tolerance: 2480 px across A4 is "300 dpi" once rounded to whole pixels
        if (f.below_minimum) f.message = "effective resolution " + std::to_string(f.effective_dpi) + " dpi is below the required " + std::to_string(minimum_dpi) + " dpi";
        out.push_back(std::move(f));
    }
    return out;
}

} // namespace vanta::image
