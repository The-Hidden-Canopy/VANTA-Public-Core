#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "vanta/ui/primitives.hpp"

namespace vanta::ui {

inline constexpr std::size_t kMaxUiFontFallbackFaces = 8U;
inline constexpr std::size_t kMaxUiFontFamilyBytes = 128U;

// A platform font face provided by the caller. This adapter never opens font
// files, shapes runs, or rasterizes glyphs; it passes stable handles and
// family names to the platform shaping service and consumes the returned
// placements.
struct UiFontFace {
    FontHandle font{kInvalidFontHandle};
    std::string family{};

    [[nodiscard]] bool valid() const noexcept {
        return font != kInvalidFontHandle && !family.empty() && family.size() <= kMaxUiFontFamilyBytes;
    }
    friend bool operator==(const UiFontFace&, const UiFontFace&) noexcept = default;
};

// An ordered fallback chain. The platform service tries faces in list order
// until the requested text is covered. The adapter validates bounds and
// uniqueness but never infers glyph coverage itself.
class UiFontFallbackList {
public:
    [[nodiscard]] bool push_back(UiFontFace face);
    void clear() noexcept { faces_.clear(); }
    [[nodiscard]] bool empty() const noexcept { return faces_.empty(); }
    [[nodiscard]] std::size_t size() const noexcept { return faces_.size(); }
    [[nodiscard]] std::span<const UiFontFace> faces() const noexcept { return faces_; }
    [[nodiscard]] const UiFontFace* primary() const noexcept {
        return faces_.empty() ? nullptr : &faces_.front();
    }

private:
    std::vector<UiFontFace> faces_{};
};

// Shaping, bidi reordering, font fallback and glyph rasterization are
// platform responsibilities: a service fills TextLayoutResult with glyph
// placements in visual order whose atlas handles name textures the platform
// owns. A consumer supplies rendering separately; these models only consume
// placements and do not implement a shaping or rasterization path.
class UiTextShapingService {
public:
    virtual ~UiTextShapingService() = default;
    [[nodiscard]] virtual bool shape(std::span<const TextRun> runs, const UiFontFallbackList& fonts,
                                     const TextLayoutConstraints& constraints, TextLayoutResult& output,
                                     std::string* error) = 0;
};

// Non-owning binding for the caller-supplied shaping service. Binding is explicit and
// shaping fails closed with a stable error when no service is bound, so an
// unimplemented shaping path can never silently produce empty text.
class UiTextShapingOwner {
public:
    void bind(UiTextShapingService* service) noexcept { service_ = service; }
    void unbind() noexcept { service_ = nullptr; }
    [[nodiscard]] bool available() const noexcept { return service_ != nullptr; }

    [[nodiscard]] bool shape(std::span<const TextRun> runs, const UiFontFallbackList& fonts,
                             const TextLayoutConstraints& constraints, TextLayoutResult& output,
                             std::string* error) const;

private:
    UiTextShapingService* service_{nullptr};
};

} // namespace vanta::ui
