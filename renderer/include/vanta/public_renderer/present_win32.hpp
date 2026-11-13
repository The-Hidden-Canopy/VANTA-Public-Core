#pragma once

#include "vanta/public_renderer/renderer.hpp"

#ifdef _WIN32
// Do not export Win32 min/max macros or change a caller's existing NOMINMAX.
#ifndef NOMINMAX
#define NOMINMAX
#define VANTA_PUBLIC_PRESENTER_UNDEF_NOMINMAX
#endif
#include <windows.h>
#ifdef VANTA_PUBLIC_PRESENTER_UNDEF_NOMINMAX
#undef VANTA_PUBLIC_PRESENTER_UNDEF_NOMINMAX
#undef NOMINMAX
#endif

namespace vanta::public_renderer {
inline constexpr std::uint32_t kWin32PresentMaxExtent=8192;
inline constexpr std::size_t kWin32PresentMaxPixels=16U*1024U*1024U;
struct Win32PresentResult : Result {
    std::uint32_t native_error{0}; // GetLastError when available; 0 can mean unspecified.
    int scanlines_copied{0}; // 0 for a fully clipped successful no-op.
};
// Copies tightly packed, top-down BGRA8 from copy_display8/FrameRunner to a
// caller-owned ordinary or memory DC. Bytes must equal width*height*4 and every
// alpha byte must be 255: SRCCOPY does not perform alpha compositing. Source
// storage must be live, immutable and independent of the destination DC bitmap.
// The destination rectangle uses the DC's logical coordinates. Existing mapping,
// clipping and stretch mode are respected; no DC settings or objects are changed.
// Source and destination are each bounded by the limits above.
//
// Argument errors are detected before drawing. Native failures may have changed
// destination pixels; they are not transactional. Call on the owning UI thread
// with external serialization. This function does not acquire/release DCs,
// create/show windows, dispatch messages, set DPI policy, synchronize to refresh,
// or allocate a staging buffer. A successful call is not a scanout guarantee.
[[nodiscard]] Win32PresentResult present_bgra8_win32(HDC destination,
    std::span<const std::uint8_t> pixels,std::uint32_t width,std::uint32_t height,
    const RECT& rectangle);
} // namespace vanta::public_renderer
#endif
