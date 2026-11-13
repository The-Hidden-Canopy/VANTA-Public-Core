#pragma once

// physical page boxes for print. Lengths are exact integers in units of 1/63500 point, so millimetres (to 0.001),
// inches (to 0.001) and half points convert without rounding; nothing is derived from a screen canvas. build_boxes() nests
// media >= bleed >= trim (the slug is the room between bleed and media), places crop and registration marks outside the trim,
// and refuses negative, zero, inverted or marks-do-not-fit input. check_content() flags text and vital graphics that sit outside
// the safety inset, artwork that stops short of the bleed, and anything past the media; check_resolution() flags images whose
// effective resolution is below the profile's minimum, with the exact figure. Coordinates use the PDF convention (origin at the
// bottom-left of the media box, y up).

#include "vanta/image/diagnostic.hpp"

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace vanta::image {

static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559 &&
              std::numeric_limits<double>::digits == 53, "This numerical API requires IEEE binary64 (FP64).");

inline constexpr std::int64_t kUnitsPerPoint = 63500;
inline constexpr std::int64_t kUnitsPerMm = 180000;
inline constexpr std::int64_t kUnitsPerInch = 4572000;
inline constexpr std::int64_t kMaxPageLength = 5000LL * kUnitsPerMm; // 5 m

struct Length {
    std::int64_t units{0};
    friend bool operator==(const Length&, const Length&) = default;
    friend auto operator<=>(const Length&, const Length&) = default;
    [[nodiscard]] static Length mm_milli(std::int64_t v) { return {checked_multiply(v, 180)}; }
    [[nodiscard]] static Length inch_milli(std::int64_t v) { return {checked_multiply(v, 4572)}; }
    [[nodiscard]] static Length half_points(std::int64_t v) { return {checked_multiply(v, 31750)}; }
    [[nodiscard]] static std::int64_t checked_multiply(std::int64_t v, std::int64_t factor) {
        if (factor <= 0 || v > std::numeric_limits<std::int64_t>::max() / factor || v < std::numeric_limits<std::int64_t>::min() / factor)
            throw std::overflow_error("print length conversion overflows");
        return v * factor;
    }
    [[nodiscard]] static std::int64_t checked_difference(std::int64_t end, std::int64_t start) {
        if ((start > 0 && end < std::numeric_limits<std::int64_t>::min() + start) ||
            (start < 0 && end > std::numeric_limits<std::int64_t>::max() + start))
            throw std::overflow_error("print box extent overflows");
        return end - start;
    }
    [[nodiscard]] double points() const noexcept { return static_cast<double>(units) / static_cast<double>(kUnitsPerPoint); }
    [[nodiscard]] double mm() const noexcept { return static_cast<double>(units) / static_cast<double>(kUnitsPerMm); }
    [[nodiscard]] double inches() const noexcept { return static_cast<double>(units) / static_cast<double>(kUnitsPerInch); }
};

struct PageBox {
    Length x0{}, y0{}, x1{}, y1{}; // lower-left and upper-right
    [[nodiscard]] Length width() const { return {Length::checked_difference(x1.units, x0.units)}; }
    [[nodiscard]] Length height() const { return {Length::checked_difference(y1.units, y0.units)}; }
    friend bool operator==(const PageBox&, const PageBox&) = default;
};

struct Insets {
    Length left{}, bottom{}, right{}, top{};
};

struct PrintPageSpec {
    Length trim_width{}, trim_height{};
    Insets bleed{};                 // each side >= 0
    Insets slug{};                  // room outside the bleed for marks, each side >= 0
    Insets safety{};                // inside the trim, each side >= 0
    bool crop_marks{true};
    bool registration_marks{false};
    Length mark_length{Length::mm_milli(5000)};
    Length mark_offset{Length::mm_milli(3000)}; // gap between the trim edge and the start of a crop mark; must be >= the bleed on that side
    Length mark_weight{Length::half_points(1)}; // 0.5 pt
};

struct MarkLine {
    Length x0{}, y0{}, x1{}, y1{};
    friend bool operator==(const MarkLine&, const MarkLine&) = default;
};
struct RegistrationTarget {
    Length cx{}, cy{}, radius{};
    friend bool operator==(const RegistrationTarget&, const RegistrationTarget&) = default;
};

struct PageBoxes {
    ImageStatusV1 status{ImageStatusV1::rejected};
    PageBox media{}, bleed{}, trim{}, safe{};
    std::vector<MarkLine> crop_lines{};            // 8 when crop marks are on
    std::vector<RegistrationTarget> registration{}; // 4 when on
    Length mark_weight{};
    std::vector<ImageDiagnosticV1> diagnostics{};
};

[[nodiscard]] PageBoxes build_boxes(const PrintPageSpec& spec);

enum class ContentKind : std::uint8_t { text, vital, artwork, background };
struct ContentItem {
    std::string id{};
    ContentKind kind{ContentKind::artwork};
    PageBox box{};                  // in the same page coordinates
};
struct PreflightFinding {
    std::string id{};
    std::string message{};
    bool error{false};              // true: would be cut off or lost; false: warning
};
[[nodiscard]] std::vector<PreflightFinding> check_content(const PageBoxes& boxes, const std::vector<ContentItem>& items);

struct PlacedImage {
    std::string id{};
    std::uint32_t pixel_width{0}, pixel_height{0};
    Length placed_width{}, placed_height{};
};
struct ResolutionFinding {
    std::string id{};
    double effective_dpi{0};        // the lower of the two axes
    bool below_minimum{false};
    std::string message{};
};
// An image is below the minimum when its effective dpi is under minimum_dpi by more than 0.5 % (whole-pixel rounding).
[[nodiscard]] std::vector<ResolutionFinding> check_resolution(const std::vector<PlacedImage>& images, double minimum_dpi);

} // namespace vanta::image
