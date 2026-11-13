// exact page boxes (A4 with 3 mm bleed), marks, preflight and resolution checks.
#include "vanta/image/print_boxes.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace vanta::image;

namespace {

void require(bool c, const std::string& m) { if (!c) throw std::runtime_error(m); }
bool near(double a, double b, double e = 1e-9) { return std::fabs(a - b) <= e; }
Insets all(Length l) { return {l, l, l, l}; }

PrintPageSpec a4() {
    PrintPageSpec s;
    s.trim_width = Length::mm_milli(210000);
    s.trim_height = Length::mm_milli(297000);
    s.bleed = all(Length::mm_milli(3000));
    s.slug = all(Length::mm_milli(10000));
    s.safety = all(Length::mm_milli(5000));
    return s;
}

} // namespace

int main() {
    try {
        // Unit conversions are exact.
        require(Length::mm_milli(25400).units == Length::inch_milli(1000).units && Length::inch_milli(1000).units == 72 * kUnitsPerPoint, "25.4 mm = 1 in = 72 pt, exactly");
        require(near(Length::mm_milli(210000).points(), 595.2755905511811, 1e-9) && near(Length::mm_milli(297000).points(), 841.8897637795276, 1e-9), "A4 is 595.2756 x 841.8898 pt");
        require(Length::half_points(1).units * 2 == kUnitsPerPoint, "half points");

        // A4 with 3 mm bleed and 10 mm slug.
        const auto b = build_boxes(a4());
        require(b.status == ImageStatusV1::accepted, "A4 builds");
        require(b.trim.width() == Length::mm_milli(210000) && b.trim.height() == Length::mm_milli(297000), "trim is exactly 210 x 297 mm");
        require(b.bleed.width() == Length::mm_milli(216000) && b.bleed.height() == Length::mm_milli(303000), "bleed box is 216 x 303 mm");
        require(b.media.width() == Length::mm_milli(236000) && b.media.height() == Length::mm_milli(323000), "media box is 236 x 323 mm");
        require(b.trim.x0 == Length::mm_milli(13000) && b.trim.y0 == Length::mm_milli(13000), "the trim starts after slug and bleed");
        require(b.media.x0.units == 0 && b.media.y0.units == 0, "the media box starts at the origin");
        require(b.safe.x0 == Length::mm_milli(18000) && b.safe.x1 == Length::mm_milli(13000 + 210000 - 5000), "the safe box is 5 mm inside the trim");
        require(b.crop_lines.size() == 8, "eight crop-mark lines");
        for (const auto& l : b.crop_lines) {
            const auto out_of = [&](Length x, Length y) { return x.units < b.media.x0.units || x.units > b.media.x1.units || y.units < b.media.y0.units || y.units > b.media.y1.units; };
            require(!out_of(l.x0, l.y0) && !out_of(l.x1, l.y1), "marks stay on the media");
            const bool inside_bleed = l.x0.units > b.bleed.x0.units && l.x1.units < b.bleed.x1.units && l.y0.units > b.bleed.y0.units && l.y1.units < b.bleed.y1.units;
            require(!inside_bleed, "marks stay outside the bleed");
        }
        // One concrete mark: the bottom-left horizontal mark starts 3 mm from the trim and runs 5 mm outward.
        bool found = false;
        for (const auto& l : b.crop_lines) found = found || (l == MarkLine{{b.trim.x0.units - 3000 * 180 - 5000 * 180}, b.trim.y0, {b.trim.x0.units - 3000 * 180}, b.trim.y0});
        require(found, "bottom-left horizontal crop mark has the exact position");

        // Registration marks.
        {
            auto s = a4();
            s.registration_marks = true;
            const auto r = build_boxes(s);
            require(r.status == ImageStatusV1::accepted && r.registration.size() == 4 && r.registration[0].cx.units == (r.trim.x0.units + r.trim.x1.units) / 2, "four registration targets on the page centre lines");
            s.slug = all(Length::mm_milli(3000));
            s.crop_marks = false;
            require(build_boxes(s).status == ImageStatusV1::rejected, "registration marks need slug room");
        }
        // Denials.
        {
            auto s = a4();
            s.trim_width = Length{0};
            require(build_boxes(s).status == ImageStatusV1::rejected, "zero trim refused");
            s = a4(); s.bleed.left = Length{-1};
            require(build_boxes(s).status == ImageStatusV1::rejected, "negative bleed refused");
            s = a4(); s.safety = all(Length::mm_milli(120000));
            require(build_boxes(s).status == ImageStatusV1::rejected, "a safety inset that eats the page is refused");
            s = a4(); s.slug = all(Length::mm_milli(2000));
            const auto small = build_boxes(s);
            require(small.status == ImageStatusV1::rejected && small.diagnostics[0].message.find("slug is too small") != std::string::npos && small.crop_lines.empty(), "marks that do not fit the slug are refused, not clipped");
            s = a4(); s.mark_offset = Length::mm_milli(1000);
            require(build_boxes(s).status == ImageStatusV1::rejected, "marks inside the bleed are refused");
            s = a4(); s.trim_width = Length{kMaxPageLength + 1};
            require(build_boxes(s).status == ImageStatusV1::rejected, "a 5 m+ page is refused");
        }
        // Preflight.
        {
            const auto box = [&](std::int64_t x0, std::int64_t y0, std::int64_t x1, std::int64_t y1) { return PageBox{Length::mm_milli(x0), Length::mm_milli(y0), Length::mm_milli(x1), Length::mm_milli(y1)}; };
            const std::vector<ContentItem> items{
                {"title", ContentKind::text, box(30000, 100000, 150000, 120000)},          // inside the safe area
                {"edge_text", ContentKind::text, box(14000, 100000, 100000, 120000)},      // inside the trim but within 5 mm of its edge
                {"bg_short", ContentKind::background, box(13000, 13000, 223000, 310000)},  // stops at the trim: short of the bleed
                {"bg_ok", ContentKind::background, box(10000, 10000, 226000, 313000)},     // covers the bleed
                {"logo_vital", ContentKind::vital, box(2000, 2000, 30000, 30000)},         // in the slug: outside safe
                {"huge", ContentKind::artwork, box(-5000, 0, 100000, 100000)},             // past the media
                {"inverted", ContentKind::artwork, box(50000, 50000, 40000, 60000)},
            };
            const auto f = check_content(b, items);
            const auto has = [&](const std::string& id, bool error) { for (const auto& x : f) if (x.id == id && x.error == error) return true; return false; };
            require(!has("title", false) && !has("title", true), "safe text raises nothing");
            require(has("edge_text", false), "text inside the safety margin is a warning");
            require(has("bg_short", false) && !has("bg_ok", false), "a background short of the bleed warns, a full one does not");
            require(has("logo_vital", false), "a vital graphic in the slug warns");
            require(has("huge", true) && has("inverted", true), "past-the-media and inverted boxes are errors");
            PageBoxes none;
            require(check_content(none, items)[0].error, "unaccepted boxes cannot be checked");
        }
        // Resolution: A4 poster at 72 dpi when 300 is required.
        {
            const std::vector<PlacedImage> imgs{
                {"photo_ok", 2480, 3508, Length::mm_milli(210000), Length::mm_milli(297000)},   // A4 at 300 dpi
                {"photo_72", 595, 842, Length::mm_milli(210000), Length::mm_milli(297000)},     // ~72 dpi
                {"wide", 3000, 900, Length::mm_milli(254000), Length::mm_milli(254000)},        // 300 x 90 dpi: the lower axis counts
                {"empty", 0, 0, Length::mm_milli(10000), Length::mm_milli(10000)},
            };
            const auto r = check_resolution(imgs, 300.0);
            require(!r[0].below_minimum && near(r[0].effective_dpi, 300.0, 0.2), "A4 at 300 dpi passes");
            require(r[1].below_minimum && r[1].message.find("below the required") != std::string::npos && near(r[1].effective_dpi, 72.0, 0.1), "a 72 dpi image is flagged with its figure");
            require(r[2].below_minimum && near(r[2].effective_dpi, 90.0, 1e-6), "the lower axis decides");
            require(r[3].below_minimum, "an image with no size is flagged");
        }
        std::cout << "image print boxes tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << "image print boxes test failure: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
