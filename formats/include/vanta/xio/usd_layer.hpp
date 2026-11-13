#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vanta::xio {

static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559 &&
              std::numeric_limits<double>::digits == 53, "This numerical API requires IEEE binary64 (FP64).");

// An OpenUSD ASCII (.usda) subset layer reader.
//
// This parser has configurable byte/item/depth limits. It produces a LAYER: prim specs, property
// specs and supported list-op metadata, with no composition. Values keep their authored text (`raw`) so a
// writer can reproduce them without a type system, and carry a parsed numeric view for the types evaluation needs.
// It never opens another file: sublayers, references and payloads are only recorded.

inline constexpr std::size_t kMaxUsdLayerBytes = 32U * 1024U * 1024U;

struct UsdVal {
    enum class Kind : std::uint8_t { none, number, string, asset, path, tuple, array, dict, token };
    Kind kind{Kind::none};
    double num{0.0};
    std::string text{};                                  // string / asset / path / token payload
    std::vector<UsdVal> items{};                         // tuple / array
    std::vector<std::pair<std::string, UsdVal>> dict{};  // dictionary entries (type is dropped)
    std::string raw{};                                   // the authored source text

    // Flattens nested tuples/arrays of numbers into one vector (empty when anything is not numeric).
    [[nodiscard]] std::vector<double> numbers() const;
    [[nodiscard]] bool is_none() const noexcept { return kind == Kind::none; }
};

enum class UsdListOpKind : std::uint8_t { explicit_, prepend, append, add, del, reorder };

struct UsdArc {
    std::string asset_path{};  // empty = internal (same layer stack)
    std::string prim_path{};   // empty = the target layer's default prim
    double layer_offset{0.0};
    double layer_scale{1.0};
    bool operator==(const UsdArc& o) const noexcept {
        return asset_path == o.asset_path && prim_path == o.prim_path && layer_offset == o.layer_offset && layer_scale == o.layer_scale;
    }
};

template <class T> struct UsdListOp {
    std::vector<T> explicit_items{};
    bool is_explicit{false};
    std::vector<T> prepended{}, appended{}, added{}, deleted{};
    [[nodiscard]] bool authored() const noexcept {
        return is_explicit || !prepended.empty() || !appended.empty() || !added.empty() || !deleted.empty();
    }
};

struct UsdTimeSample {
    double time{0.0};
    UsdVal value{};  // kind none = a blocked sample
};

struct UsdAttributeSpec {
    std::string name{};
    std::string type_name{};  // e.g. "double3", "token[]"
    bool custom{false};
    bool uniform{false};
    bool has_default{false};
    UsdVal default_value{};
    bool default_blocked{false};
    std::vector<UsdTimeSample> samples{};  // sorted by time
    UsdListOp<std::string> connections{};  // authored path strings
    std::vector<std::pair<std::string, UsdVal>> metadata{};
};

struct UsdRelationshipSpec {
    std::string name{};
    bool custom{false};
    UsdListOp<std::string> targets{};
};

struct UsdPrimSpec;

struct UsdVariantSpec {
    std::string name{};
    std::vector<UsdPrimSpec> content{};  // exactly one element: the variant's content as a prim spec body
};

struct UsdVariantSetSpec {
    std::string name{};
    std::vector<UsdVariantSpec> variants{};
};

enum class UsdSpecifier : std::uint8_t { def, over, class_ };

struct UsdPrimSpec {
    UsdSpecifier specifier{UsdSpecifier::def};
    std::string type_name{};
    std::string name{};
    std::optional<std::string> kind{};
    std::optional<bool> active{};
    std::optional<bool> instanceable{};
    UsdListOp<UsdArc> references{}, payloads{};
    UsdListOp<std::string> inherits{}, specializes{};
    UsdListOp<std::string> variant_set_names{};
    UsdListOp<std::string> api_schemas{};
    std::vector<std::pair<std::string, std::string>> variant_selection{};  // set -> variant ("" = explicitly none)
    std::vector<UsdAttributeSpec> attributes{};
    std::vector<UsdRelationshipSpec> relationships{};
    std::vector<UsdPrimSpec> children{};
    std::vector<UsdVariantSetSpec> variant_sets{};
    std::vector<std::string> property_order{};  // names in authored order (attributes and relationships)
    std::vector<std::string> unrecognised_metadata{};

    [[nodiscard]] const UsdAttributeSpec* attribute(std::string_view n) const noexcept;
    [[nodiscard]] const UsdRelationshipSpec* relationship(std::string_view n) const noexcept;
};

struct UsdSubLayer {
    std::string asset_path{};
    double offset{0.0};
    double scale{1.0};
};

struct UsdLayer {
    std::string identifier{};
    std::vector<UsdSubLayer> sublayers{};  // strongest first
    std::string default_prim{};
    std::optional<std::string> up_axis{};
    std::optional<double> meters_per_unit{};
    std::optional<double> time_codes_per_second{};
    std::optional<double> start_time_code{}, end_time_code{};
    std::vector<UsdPrimSpec> root_prims{};
    std::size_t prim_count{0};
    std::uint64_t digest{0};  // FNV-1a over the source bytes

    [[nodiscard]] const UsdPrimSpec* find_root(std::string_view name) const noexcept;
};

struct UsdParseLimits {
    std::size_t max_bytes{kMaxUsdLayerBytes};
    std::size_t max_prims{200'000};
    std::size_t max_depth{64};
    std::size_t max_value_items{4'000'000};  // total array/tuple elements in a layer
    std::size_t max_properties_per_prim{10'000};
};

struct UsdParseResult {
    std::optional<UsdLayer> layer{};
    std::string error{};
    std::size_t line{0};
    [[nodiscard]] bool ok() const noexcept { return layer.has_value() && error.empty(); }
};

[[nodiscard]] UsdParseResult parse_usda(std::string_view text, const std::string& identifier, const UsdParseLimits& limits = {});

// Serialises a prim spec tree back to USDA (used by the exporter). Values are written from their authored text.
[[nodiscard]] std::string write_usda_prim(const UsdPrimSpec& prim, int indent);
[[nodiscard]] std::string write_usda_layer(const UsdLayer& layer);

}  // namespace vanta::xio
