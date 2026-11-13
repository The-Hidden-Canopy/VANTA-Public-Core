#include "vanta/public_renderer/present_win32.hpp"
#include "vanta/public_renderer/frame_runner.hpp"

#include <array>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace pr=vanta::public_renderer;
namespace rt=vanta::public_runtime;
void require(bool value,const char* text) { if(!value) throw std::runtime_error(text); }
struct Surface {
    HDC dc{};HBITMAP bitmap{};HGDIOBJ previous{};
    Surface() {
        dc=CreateCompatibleDC(nullptr);
        if(!dc) throw std::runtime_error("create offscreen DC");
        BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=8;info.bmiHeader.biHeight=-8;info.bmiHeader.biPlanes=1;
        info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;void* bits=nullptr;
        bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        if(!bitmap) {DeleteDC(dc);dc=nullptr;throw std::runtime_error("create offscreen bitmap");}
        previous=SelectObject(dc,bitmap);
        if(!previous || previous==HGDI_ERROR) {
            DeleteObject(bitmap);DeleteDC(dc);bitmap=nullptr;dc=nullptr;
            throw std::runtime_error("select offscreen bitmap");
        }
        clear();
    }
    ~Surface() {if(dc && previous) SelectObject(dc,previous);if(bitmap) DeleteObject(bitmap);if(dc) DeleteDC(dc);}
    Surface(const Surface&)=delete;Surface& operator=(const Surface&)=delete;
    void clear() {require(PatBlt(dc,0,0,8,8,BLACKNESS)!=FALSE,"clear offscreen pixels");}
    std::vector<COLORREF> snapshot() const {
        std::vector<COLORREF> result;
        for(int y=0;y<8;++y) for(int x=0;x<8;++x) result.push_back(GetPixel(dc,x,y));
        return result;
    }
};
void pixel_and_failure_tests() {
    Surface surface;
    const std::array<std::uint8_t,16> pixels{0,0,255,255, 0,255,0,255, 255,0,0,255, 255,255,255,255};
    const RECT target{1,1,3,3};
    const auto map=GetMapMode(surface.dc),stretch=GetStretchBltMode(surface.dc);
    const auto result=pr::present_bgra8_win32(surface.dc,pixels,2,2,target);
    require(result.succeeded() && result.scanlines_copied>0,"present to offscreen bitmap");
    require(GetPixel(surface.dc,1,1)==RGB(255,0,0) && GetPixel(surface.dc,2,1)==RGB(0,255,0) &&
            GetPixel(surface.dc,1,2)==RGB(0,0,255) && GetPixel(surface.dc,2,2)==RGB(255,255,255),"BGRA channels and top-down orientation");
    require(GetPixel(surface.dc,0,0)==RGB(0,0,0),"pixels outside destination preserved");
    require(GetMapMode(surface.dc)==map && GetStretchBltMode(surface.dc)==stretch,"DC modes preserved");
    const auto saved=surface.snapshot();
    auto transparent=pixels;transparent[15]=128;
    require(!pr::present_bgra8_win32(surface.dc,transparent,2,2,target),"transparent source rejected");
    require(!pr::present_bgra8_win32(surface.dc,std::span(pixels).first(15),2,2,target),"short bytes rejected");
    require(!pr::present_bgra8_win32(surface.dc,pixels,0,2,target),"zero extent rejected");
    require(!pr::present_bgra8_win32(surface.dc,pixels,2,2,{2,1,1,3}),"reversed target rejected");
    require(pr::present_bgra8_win32(surface.dc,pixels,8193,1,target).code==pr::Error::capacity_exceeded,"source extent bound");
    require(pr::present_bgra8_win32(surface.dc,pixels,2,2,{0,0,8193,1}).code==pr::Error::capacity_exceeded,"target extent bound");
    require(pr::present_bgra8_win32(surface.dc,pixels,2,2,{0,0,8192,8192}).code==pr::Error::capacity_exceeded,"target pixel budget");
    require(!pr::present_bgra8_win32(nullptr,pixels,2,2,target),"null DC rejected");
    require(!pr::present_bgra8_win32(reinterpret_cast<HDC>(surface.bitmap),pixels,2,2,target),"wrong GDI object rejected");
    require(surface.snapshot()==saved,"argument rejection occurs before drawing");
    const auto clipped=pr::present_bgra8_win32(surface.dc,pixels,2,2,{20,20,22,22});
    require(clipped.succeeded() && clipped.scanlines_copied==0 && surface.snapshot()==saved,"fully clipped target is a no-op");
    surface.clear();
    HRGN region=CreateRectRgn(2,2,3,3);require(region!=nullptr,"create offscreen clip");
    const auto selected=SelectClipRgn(surface.dc,region);DeleteObject(region);
    require(selected!=ERROR,"select offscreen clip");
    require(pr::present_bgra8_win32(surface.dc,pixels,2,2,target).succeeded(),"respect partial clipping");
    RECT clip{};require(GetClipBox(surface.dc,&clip)!=ERROR && clip.left==2 && clip.top==2 && clip.right==3 && clip.bottom==3,"clip state unchanged");
    require(SelectClipRgn(surface.dc,nullptr)!=ERROR,"clear test clip");
    require(GetPixel(surface.dc,2,2)==RGB(255,255,255) && GetPixel(surface.dc,1,1)==RGB(0,0,0),"only clipped intersection drawn");
    surface.clear();
    require(SetStretchBltMode(surface.dc,COLORONCOLOR)!=0,"select caller stretch mode");
    require(pr::present_bgra8_win32(surface.dc,pixels,2,2,{0,0,4,4}).succeeded(),"scale presentation");
    require(GetPixel(surface.dc,0,0)==RGB(255,0,0) && GetPixel(surface.dc,3,3)==RGB(255,255,255) &&
            GetStretchBltMode(surface.dc)==COLORONCOLOR,"caller scaling mode respected");
}
void runtime_to_native_test() {
    Surface surface;rt::Runtime runtime;
    rt::CommandBuffer commands;
    require(commands.create("native test quad",{}, {},rt::MeshInstance{1,{1,0,0,1}}),"queue native test scene");
    require(runtime.edit(commands).accepted,"create native test scene");
    pr::ReferenceRenderer renderer;
    const pr::MeshData mesh{{{{-1,-1,0.5F},{0,0,1},{0,0}},{{1,-1,0.5F},{0,0,1},{1,0}},
        {{1,1,0.5F},{0,0,1},{1,1}},{{-1,1,0.5F},{0,0,1},{0,1}}},{0,1,2,0,2,3},0};
    require(renderer.put_mesh(1,mesh).succeeded(),"upload native test mesh");
    pr::FrameRunner runner(runtime,renderer);std::array<std::uint8_t,8*8*4> display{};
    pr::FrameRequest request;request.render.width=8;request.render.height=8;
    request.render.lighting.ambient=1;request.render.lighting.diffuse=0;
    request.display={1,false,false};request.layout.format=pr::DisplayFormat::bgra8;request.destination=display;
    const auto frame=runner.render_current(request);require(frame.succeeded(),"runtime to display bytes");
    require(pr::present_bgra8_win32(surface.dc,display,8,8,{0,0,8,8}).succeeded(),"display bytes to native surface");
    for(int y=0;y<8;++y) for(int x=0;x<8;++x)
        require(GetPixel(surface.dc,x,y)==RGB(255,0,0),"actual runtime scene reaches GDI pixels");
}
int main() {
    try {pixel_and_failure_tests();runtime_to_native_test();std::cout<<"public offscreen Win32 presentation contracts passed\n";return 0;}
    catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
