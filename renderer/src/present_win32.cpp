#include "vanta/public_renderer/present_win32.hpp"

#ifdef _WIN32
namespace vanta::public_renderer {
namespace {
Win32PresentResult invalid(Error code,const char* message) {
    Win32PresentResult result;result.code=code;result.message=message;return result;
}
Win32PresentResult native_failure(const char* message) {
    const auto native=GetLastError();
    auto result=invalid(Error::platform_failure,message);result.native_error=native;return result;
}
}
Win32PresentResult present_bgra8_win32(HDC dc,std::span<const std::uint8_t> pixels,
                                     std::uint32_t width,std::uint32_t height,const RECT& rectangle) {
    const auto target_width=static_cast<std::int64_t>(rectangle.right)-rectangle.left;
    const auto target_height=static_cast<std::int64_t>(rectangle.bottom)-rectangle.top;
    if(!dc || width==0 || height==0 || target_width<=0 || target_height<=0)
        return invalid(Error::invalid_argument,"invalid presentation DC or dimensions");
    const auto count=static_cast<std::uint64_t>(width)*height;
    if(width>kWin32PresentMaxExtent || height>kWin32PresentMaxExtent || count>kWin32PresentMaxPixels ||
       target_width>kWin32PresentMaxExtent || target_height>kWin32PresentMaxExtent ||
       static_cast<std::uint64_t>(target_width)*static_cast<std::uint64_t>(target_height)>kWin32PresentMaxPixels)
        return invalid(Error::capacity_exceeded,"presentation exceeds the source or destination pixel limit");
    if(pixels.size()!=count*4)
        return invalid(Error::invalid_argument,"presentation requires exactly packed BGRA8 bytes");
    const auto type=GetObjectType(dc);
    if(type!=OBJ_DC && type!=OBJ_MEMDC)
        return invalid(Error::invalid_argument,"presentation requires an ordinary or memory device context");
    for(std::size_t i=3;i<pixels.size();i+=4)
        if(pixels[i]!=255)
            return invalid(Error::invalid_argument,"GDI presentation requires opaque pixels; compose alpha before presentation");
    RECT clip{};SetLastError(ERROR_SUCCESS);
    const auto clip_kind=GetClipBox(dc,&clip);
    if(clip_kind==ERROR) return native_failure("could not query the presentation clip region");
    if(clip_kind==NULLREGION || !RectVisible(dc,&rectangle)) return {};
    BITMAPINFO bitmap{};
    bitmap.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    bitmap.bmiHeader.biWidth=static_cast<LONG>(width);
    bitmap.bmiHeader.biHeight=-static_cast<LONG>(height); // Top-down source.
    bitmap.bmiHeader.biPlanes=1;bitmap.bmiHeader.biBitCount=32;bitmap.bmiHeader.biCompression=BI_RGB;
    bitmap.bmiHeader.biSizeImage=static_cast<DWORD>(pixels.size());
    SetLastError(ERROR_SUCCESS);
    const auto copied=StretchDIBits(dc,rectangle.left,rectangle.top,static_cast<int>(target_width),static_cast<int>(target_height),
                                  0,0,static_cast<int>(width),static_cast<int>(height),pixels.data(),&bitmap,DIB_RGB_COLORS,SRCCOPY);
    if(copied==0 || copied==static_cast<int>(GDI_ERROR))
        return native_failure("GDI could not copy the presentation pixels");
    Win32PresentResult result;result.scanlines_copied=copied;return result;
}
} // namespace vanta::public_renderer
#endif
