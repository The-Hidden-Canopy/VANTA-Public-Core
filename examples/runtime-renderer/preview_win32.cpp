#include "vanta/public_renderer/frame_runner.hpp"
#include "vanta/public_renderer/present_win32.hpp"

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace rt = vanta::public_runtime;
namespace pr = vanta::public_renderer;

namespace {
constexpr std::uint32_t width = 320, height = 240;
struct Preview {
    rt::Runtime runtime;
    pr::ReferenceRenderer renderer;
    pr::FrameRunner runner{runtime, renderer};
    vanta::core::EntityId triangle{};
    std::vector<std::uint8_t> pixels = std::vector<std::uint8_t>(width * height * 4);
    float position = 0;
    bool failed = false;

    Preview() {
        const pr::MeshData shape{
            {{{-0.30F,-0.40F,0.5F},{0,0,1},{0,0}},
             {{ 0.30F,-0.40F,0.5F},{0,0,1},{1,0}},
             {{ 0.00F, 0.40F,0.5F},{0,0,1},{0.5F,1}}},
            {0,1,2},0};
        rt::CommandBuffer commands;
        if (!runtime.valid() || !renderer.put_mesh(1,shape)
            || !commands.create("Preview triangle",{}, {},rt::MeshInstance{1,{0.20F,0.70F,1,1}}))
            throw std::runtime_error("Preview initialization failed");
        const auto result = runtime.edit(commands);
        if (!result.accepted || result.created.size() != 1)
            throw std::runtime_error("Preview scene creation failed");
        triangle = result.created.front();
        if (!render()) throw std::runtime_error("Preview frame failed");
    }

    bool render() {
        pr::FrameRequest request;
        request.render.width = width;
        request.render.height = height;
        request.render.clear = {0.035F,0.045F,0.06F,1};
        request.render.lighting.ambient = 1;
        request.render.lighting.diffuse = 0;
        request.layout.format = pr::DisplayFormat::bgra8;
        request.destination = pixels;
        return runner.render_current(request).succeeded();
    }

    bool move(float next) {
        next = std::clamp(next,-0.6F,0.6F);
        rt::Transform transform;
        transform.position.x = next;
        rt::CommandBuffer commands;
        if (!commands.set_transform(triangle,transform) || !runtime.edit(commands).accepted)
            return false;
        position = next; // Committed edit; render failure must not imply rollback.
        return render();
    }
};

int self_test() {
    Preview preview;
    const auto initial = preview.pixels;
    if (!preview.move(0.4F) || preview.pixels == initial || preview.runtime.tick() != 0)
        return 1;
    if (!preview.move(0) || preview.pixels != initial)
        return 2;
    if (!preview.move(5.0F) || preview.position != 0.6F)
        return 3;
    for (std::size_t i = 3; i < preview.pixels.size(); i += 4)
        if (preview.pixels[i] != 255) return 4;
    return 0;
}

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) noexcept {
    auto* preview = reinterpret_cast<Preview*>(GetWindowLongPtrW(window,GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lparam);
        preview = static_cast<Preview*>(create->lpCreateParams);
        SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(preview));
    }
    switch (message) {
    case WM_KEYDOWN:
        if (preview && (wparam == VK_LEFT || wparam == VK_RIGHT || wparam == VK_HOME)) {
            try {
                const float next = wparam == VK_HOME ? 0 : preview->position + (wparam == VK_LEFT ? -0.1F : 0.1F);
                preview->failed = !preview->move(next);
            } catch (...) { preview->failed = true; }
            InvalidateRect(window,nullptr,FALSE);
            return 0;
        }
        break;
    case WM_SIZE:
        InvalidateRect(window,nullptr,FALSE);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(window,&paint);
        if (dc) {
            RECT client{};
            GetClientRect(window,&client);
            FillRect(dc,&client,reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1));
            if (preview) {
                const LONG available_w = std::clamp(client.right - 24L,0L,1024L);
                const LONG available_h = std::clamp(client.bottom - 64L,0L,768L);
                const LONG w = available_w * 3 <= available_h * 4 ? available_w : available_h * 4 / 3;
                const LONG h = w * 3 / 4;
                bool shown = false;
                if (w > 0 && h > 0) {
                    const LONG left = (client.right - w) / 2;
                    const RECT target{left,12,left+w,12+h};
                    try { shown = pr::present_bgra8_win32(dc,preview->pixels,width,height,target).succeeded(); }
                    catch (...) { shown = false; }
                }
                RECT label{12,client.bottom-44,client.right-12,client.bottom-8};
                SetBkMode(dc,TRANSPARENT);
                const wchar_t* text = preview->failed || !shown
                    ? L"Preview unavailable or last completed frame retained. Press Home to retry render."
                    : L"Public CPU renderer preview  |  Left / Right: move  |  Home: reset";
                DrawTextW(dc,text,-1,&label,DT_LEFT|DT_WORDBREAK|DT_NOPREFIX);
            }
        }
        EndPaint(window,&paint);
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    case WM_NCDESTROY:
        SetWindowLongPtrW(window,GWLP_USERDATA,0);
        break;
    default: break;
    }
    return DefWindowProcW(window,message,wparam,lparam);
}
} // namespace

int WINAPI WinMain(HINSTANCE instance,HINSTANCE,LPSTR command_line,int show) {
    try {
        if (std::string_view(command_line) == "--self-test") return self_test();
        Preview preview;
        constexpr wchar_t class_name[] = L"VantaPublicCorePreview";
        WNDCLASSW window_class{};
        window_class.lpfnWndProc = window_proc;
        window_class.hInstance = instance;
        window_class.hCursor = LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
        window_class.lpszClassName = class_name;
        if (!RegisterClassW(&window_class)) return 1;
        HWND window = CreateWindowExW(0,class_name,L"VANTA Public Core - Native Preview",
            WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,760,600,
            nullptr,nullptr,instance,&preview);
        if (!window) return 2;
        ShowWindow(window,show);
        MSG message{};
        while (true) {
            const BOOL result = GetMessageW(&message,nullptr,0,0);
            if (result == -1) return 3;
            if (result == 0) return static_cast<int>(message.wParam);
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    } catch (...) { return 4; }
}
