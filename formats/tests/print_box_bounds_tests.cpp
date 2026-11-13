#include "vanta/image/print_boxes.hpp"
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace vanta::image;
namespace {
void check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
template<class F> void overflows(F f) {
    bool caught = false;
    try { f(); } catch (const std::overflow_error&) { caught = true; }
    check(caught, "arithmetic overflow must be reported");
}
}
int main() {
    try {
        const auto high = std::numeric_limits<std::int64_t>::max();
        const auto low = std::numeric_limits<std::int64_t>::min();
        overflows([&] { (void)Length::mm_milli(high); });
        overflows([&] { (void)Length::inch_milli(low); });
        overflows([&] { (void)Length::half_points(high); });
        check(Length::mm_milli(high/180).units == (high/180)*180, "maximum nonoverflowing conversion accepted");
        check(Length::mm_milli(low/180).units == (low/180)*180, "minimum nonoverflowing conversion accepted");
        overflows([&] { (void)PageBox{{low},{0},{high},{1}}.width(); });
        overflows([&] { (void)PageBox{{0},{high},{1},{low}}.height(); });
        PrintPageSpec spec;
        spec.trim_width = spec.trim_height = Length::mm_milli(100000);
        spec.mark_length = {high};
        check(build_boxes(spec).status == ImageStatusV1::rejected, "huge mark length refused before addition");
        spec.mark_length = Length::mm_milli(5000);
        spec.mark_offset = {high};
        check(build_boxes(spec).status == ImageStatusV1::rejected, "huge mark offset refused before addition");
        const std::vector<PlacedImage> images{{"test",300,300,Length::inch_milli(1000),Length::inch_milli(1000)}};
        for (const auto value : {0.0, -1.0, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()})
            check(check_resolution(images,value)[0].below_minimum, "invalid DPI threshold reported");
        check(!check_resolution(images,300)[0].below_minimum, "ordinary DPI check unchanged");
        std::cout << "Print box bounds tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
