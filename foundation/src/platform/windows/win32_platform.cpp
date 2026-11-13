#define UNICODE
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include "vanta/platform/application.hpp"
#include "vanta/platform/input_queue.hpp"

#include "vanta/platform/clock.hpp"

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace vanta::platform {

namespace {

constexpr wchar_t kWindowClassName[] = L"VantaPlatformWindow";
constexpr DeviceId kSystemDevice = 1U;

[[nodiscard]] std::wstring utf8_to_wide(std::string_view value) {
    if (value.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                                           static_cast<int>(value.size()), nullptr, 0);
    if (length <= 0) return std::wstring(value.begin(), value.end());
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    (void)MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()),
                              result.data(), length);
    return result;
}

[[nodiscard]] std::string wide_to_utf8(std::wstring_view value) {
    if (value.empty()) return {};
    const int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                                           static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    if (length <= 0) return std::string(value.begin(), value.end());
    std::string result(static_cast<std::size_t>(length), '\0');
    (void)WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()),
                              result.data(), length, nullptr, nullptr);
    return result;
}

[[nodiscard]] std::string win32_error(std::string_view operation) {
    return std::string(operation) + " failed with error " + std::to_string(GetLastError());
}

[[nodiscard]] ModifierMask current_modifiers() noexcept {
    ModifierMask modifiers = 0;
    if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) modifiers |= modifier_shift;
    if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) modifiers |= modifier_control;
    if ((GetKeyState(VK_MENU) & 0x8000) != 0) modifiers |= modifier_alt;
    if ((GetKeyState(VK_LWIN) & 0x8000) != 0 || (GetKeyState(VK_RWIN) & 0x8000) != 0) {
        modifiers |= modifier_super;
    }
    return modifiers;
}

[[nodiscard]] POINT client_pointer(HWND window) noexcept {
    POINT point{};
    (void)GetCursorPos(&point);
    (void)ScreenToClient(window, &point);
    return point;
}

class Win32Window;

class Win32Application final : public Application {
public:
    explicit Win32Application(const ApplicationConfig& config) : application_name_(config.application_name) {
        instance_ = GetModuleHandleW(nullptr);
        WNDCLASSEXW window_class{};
        window_class.cbSize = sizeof(window_class);
        window_class.hInstance = instance_;
        window_class.lpfnWndProc = &Win32Application::window_proc;
        window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        window_class.hbrBackground = nullptr;
        window_class.lpszClassName = kWindowClassName;
        if (RegisterClassExW(&window_class) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            initialization_error_ = win32_error("RegisterClassExW");
        }
    }

    ~Win32Application() override {
        exit_requested_ = true;
        if (windows_.empty()) (void)UnregisterClassW(kWindowClassName, instance_);
    }

    [[nodiscard]] bool ready() const noexcept { return initialization_error_.empty(); }
    [[nodiscard]] const std::string& initialization_error() const noexcept { return initialization_error_; }

    [[nodiscard]] ResultValue<std::unique_ptr<Window>> create_window(
        const WindowDescription& description) override;
    [[nodiscard]] bool pump_events() noexcept override {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0) {
            if (message.message == WM_QUIT) {
                exit_requested_ = true;
                break;
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        return !exit_requested_;
    }

    [[nodiscard]] std::vector<InputEvent> drain_input() override {
        std::vector<InputEvent> result = input_.take();
        input_.clear();
        return result;
    }

    void request_exit() noexcept override {
        exit_requested_ = true;
        PostQuitMessage(0);
    }

    [[nodiscard]] bool exit_requested() const noexcept override { return exit_requested_; }

private:
    friend class Win32Window;

    static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM w_param, LPARAM l_param);

    void enqueue(WindowId window, DeviceId device, InputEventType type, InputPayload payload = {}) {
        (void)input_.push({monotonic_time_nanoseconds(), window, device, type, current_modifiers(), std::move(payload)});
    }

    void handle_raw_input(HWND window, LPARAM l_param);
    [[nodiscard]] bool register_raw_input(HWND window) noexcept;
    void on_window_destroyed(HWND window);
    void register_window(HWND window, Win32Window* value) { windows_.emplace(window, value); }
    void unregister_window(HWND window) { windows_.erase(window); }

    HINSTANCE instance_{nullptr};
    std::string application_name_{};
    std::string initialization_error_{};
    std::unordered_map<HWND, Win32Window*> windows_{};
    InputEventQueue input_{};
    WindowId next_window_id_{1};
    bool exit_requested_{false};
};

class Win32Window final : public Window {
public:
    Win32Window(Win32Application& application, WindowId id, WindowDescription description)
        : application_(application), id_(id), description_(std::move(description)) {}

    ~Win32Window() override {
        if (hwnd_ != nullptr) {
            DestroyWindow(hwnd_);
            hwnd_ = nullptr;
        }
    }

    [[nodiscard]] WindowId id() const noexcept override { return id_; }
    [[nodiscard]] WindowState state() const noexcept override { return state_; }

    void set_title(std::string_view title) override {
        description_.title = title;
        if (hwnd_ != nullptr) (void)SetWindowTextW(hwnd_, utf8_to_wide(title).c_str());
    }

    void set_cursor(CursorShape shape) noexcept override { cursor_ = shape; }

    void request_close() noexcept override {
        state_.close_requested = true;
        if (hwnd_ != nullptr) (void)PostMessageW(hwnd_, WM_CLOSE, 0, 0);
    }

    [[nodiscard]] NativeWindowToken native_token() const noexcept override {
        return {reinterpret_cast<void*>(hwnd_)};
    }

    void attach(HWND window) {
        hwnd_ = window;
        update_state();
    }

    [[nodiscard]] HWND native_handle() const noexcept { return hwnd_; }

    LRESULT handle_message(UINT message, WPARAM w_param, LPARAM l_param) {
        switch (message) {
        case WM_INPUT:
            application_.handle_raw_input(hwnd_, l_param);
            return 0;
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
        case WM_KEYUP:
        case WM_SYSKEYUP: {
            const bool released = message == WM_KEYUP || message == WM_SYSKEYUP;
            const std::uint32_t message_bits = static_cast<std::uint32_t>(l_param);
            const std::uint32_t scan_code = (message_bits >> 16U) & 0xffU;
            const std::uint32_t physical_key = scan_code | ((message_bits & (1U << 24U)) != 0U ? 0x100U : 0U);
            const bool repeat = !released && (message_bits & (1U << 30U)) != 0U;
            application_.enqueue(id_, kSystemDevice, released ? InputEventType::key_up : InputEventType::key_down,
                                 KeyInput{static_cast<std::uint32_t>(w_param), physical_key, repeat});
            if (message == WM_SYSKEYDOWN || message == WM_SYSKEYUP) {
                return DefWindowProcW(hwnd_, message, w_param, l_param);
            }
            return 0;
        }
        case WM_CLOSE:
            state_.close_requested = true;
            (void)DestroyWindow(hwnd_);
            return 0;
        case WM_DESTROY:
            state_.close_requested = true;
            application_.on_window_destroyed(hwnd_);
            return 0;
        case WM_SETFOCUS:
            state_.focused = true;
            (void)application_.register_raw_input(hwnd_);
            application_.enqueue(id_, kSystemDevice, InputEventType::window_focus);
            return 0;
        case WM_KILLFOCUS:
            state_.focused = false;
            application_.enqueue(id_, kSystemDevice, InputEventType::window_blur);
            return 0;
        case WM_SIZE:
            state_.minimized = w_param == SIZE_MINIMIZED;
            update_state();
            application_.enqueue(id_, kSystemDevice, InputEventType::window_resize,
                                 WindowInput{state_.logical_extent, state_.pixel_extent, state_.dpi_scale});
            return 0;
        case WM_DPICHANGED:
            update_state();
            application_.enqueue(id_, kSystemDevice, InputEventType::window_dpi_changed,
                                 WindowInput{state_.logical_extent, state_.pixel_extent, state_.dpi_scale});
            return 0;
        case WM_MOUSEMOVE:
            if (!pointer_inside_) {
                pointer_inside_ = true;
                TRACKMOUSEEVENT tracking{sizeof(TRACKMOUSEEVENT), TME_LEAVE, hwnd_, 0};
                (void)TrackMouseEvent(&tracking);
                application_.enqueue(id_, kSystemDevice, InputEventType::pointer_enter);
            }
            application_.enqueue(id_, kSystemDevice, InputEventType::pointer_move,
                                 PointerInput{static_cast<float>(static_cast<short>(LOWORD(l_param))),
                                              static_cast<float>(static_cast<short>(HIWORD(l_param))), 0.0F, 0.0F, 0});
            return 0;
        case WM_MOUSELEAVE:
            pointer_inside_ = false;
            application_.enqueue(id_, kSystemDevice, InputEventType::pointer_leave);
            return 0;
        case WM_LBUTTONDOWN:
            SetCapture(hwnd_);
            application_.enqueue(id_, kSystemDevice, InputEventType::pointer_down,
                                 PointerInput{static_cast<float>(static_cast<short>(LOWORD(l_param))),
                                              static_cast<float>(static_cast<short>(HIWORD(l_param))), 0.0F, 0.0F, 1});
            return 0;
        case WM_LBUTTONUP:
            if (GetCapture() == hwnd_) ReleaseCapture();
            application_.enqueue(id_, kSystemDevice, InputEventType::pointer_up,
                                 PointerInput{static_cast<float>(static_cast<short>(LOWORD(l_param))),
                                              static_cast<float>(static_cast<short>(HIWORD(l_param))), 0.0F, 0.0F, 1});
            return 0;
        case WM_RBUTTONDOWN:
            SetCapture(hwnd_);
            application_.enqueue(id_, kSystemDevice, InputEventType::pointer_down,
                                 PointerInput{static_cast<float>(static_cast<short>(LOWORD(l_param))),
                                              static_cast<float>(static_cast<short>(HIWORD(l_param))), 0.0F, 0.0F, 2});
            return 0;
        case WM_RBUTTONUP:
            if (GetCapture() == hwnd_) ReleaseCapture();
            application_.enqueue(id_, kSystemDevice, InputEventType::pointer_up,
                                 PointerInput{static_cast<float>(static_cast<short>(LOWORD(l_param))),
                                              static_cast<float>(static_cast<short>(HIWORD(l_param))), 0.0F, 0.0F, 2});
            return 0;
        case WM_MBUTTONDOWN:
            SetCapture(hwnd_);
            application_.enqueue(id_, kSystemDevice, InputEventType::pointer_down,
                                 PointerInput{static_cast<float>(static_cast<short>(LOWORD(l_param))),
                                              static_cast<float>(static_cast<short>(HIWORD(l_param))), 0.0F, 0.0F, 3});
            return 0;
        case WM_MBUTTONUP:
            if (GetCapture() == hwnd_) ReleaseCapture();
            application_.enqueue(id_, kSystemDevice, InputEventType::pointer_up,
                                 PointerInput{static_cast<float>(static_cast<short>(LOWORD(l_param))),
                                              static_cast<float>(static_cast<short>(HIWORD(l_param))), 0.0F, 0.0F, 3});
            return 0;
        case WM_MOUSEWHEEL: {
            const POINT point{static_cast<short>(LOWORD(l_param)), static_cast<short>(HIWORD(l_param))};
            POINT client = point;
            (void)ScreenToClient(hwnd_, &client);
            application_.enqueue(id_, kSystemDevice, InputEventType::pointer_wheel,
                                 WheelInput{static_cast<float>(client.x), static_cast<float>(client.y),
                                            static_cast<float>(static_cast<short>(HIWORD(w_param))) / WHEEL_DELTA});
            return 0;
        }
        case WM_CAPTURECHANGED:
            application_.enqueue(id_, kSystemDevice, InputEventType::pointer_capture_lost);
            return 0;
        case WM_CHAR:
            emit_text(static_cast<char32_t>(w_param));
            return 0;
        case WM_UNICHAR:
            if (w_param == UNICODE_NOCHAR) return TRUE;
            emit_codepoint(static_cast<char32_t>(w_param));
            return 0;
        case WM_DROPFILES:
            emit_drop(reinterpret_cast<HDROP>(static_cast<std::uintptr_t>(w_param)));
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(l_param) == HTCLIENT) {
                SetCursor(cursor_handle());
                return TRUE;
            }
            break;
        default:
            break;
        }
        return DefWindowProcW(hwnd_, message, w_param, l_param);
    }

private:
    friend class Win32Application;

    void update_state() noexcept {
        if (hwnd_ == nullptr) return;
        RECT client{};
        (void)GetClientRect(hwnd_, &client);
        state_.pixel_extent = {static_cast<std::uint32_t>(std::max(0L, client.right - client.left)),
                               static_cast<std::uint32_t>(std::max(0L, client.bottom - client.top))};
        const UINT dpi = GetDpiForWindow(hwnd_);
        state_.dpi_scale = dpi == 0U ? 1.0F : static_cast<float>(dpi) / 96.0F;
        state_.logical_extent = {
            static_cast<std::uint32_t>(static_cast<float>(state_.pixel_extent.width) / state_.dpi_scale),
            static_cast<std::uint32_t>(static_cast<float>(state_.pixel_extent.height) / state_.dpi_scale)};
        state_.focused = GetFocus() == hwnd_;
        state_.minimized = IsIconic(hwnd_) != FALSE;
        state_.visible = IsWindowVisible(hwnd_) != FALSE;
    }

    void emit_text(char32_t code_unit) {
        if (code_unit >= 0xD800U && code_unit <= 0xDBFFU) {
            pending_high_surrogate_ = code_unit;
            return;
        }
        if (code_unit >= 0xDC00U && code_unit <= 0xDFFFU && pending_high_surrogate_ != 0) {
            const char32_t codepoint = 0x10000U + ((pending_high_surrogate_ - 0xD800U) << 10U) +
                                       (code_unit - 0xDC00U);
            pending_high_surrogate_ = 0;
            emit_codepoint(codepoint);
            return;
        }
        if (pending_high_surrogate_ != 0) {
            emit_codepoint(pending_high_surrogate_);
            pending_high_surrogate_ = 0;
        }
        emit_codepoint(code_unit);
    }

    void emit_codepoint(char32_t codepoint) {
        application_.enqueue(id_, kSystemDevice, InputEventType::text_input, TextInput{codepoint});
    }

    void emit_drop(HDROP drop) {
        const UINT count = DragQueryFileW(drop, 0xFFFFFFFFU, nullptr, 0);
        FileDropInput payload{};
        payload.paths.reserve(count);
        for (UINT index = 0; index < count; ++index) {
            const UINT length = DragQueryFileW(drop, index, nullptr, 0);
            std::wstring path(length, L'\0');
            (void)DragQueryFileW(drop, index, path.data(), length + 1U);
            payload.paths.emplace_back(wide_to_utf8(path));
        }
        DragFinish(drop);
        application_.enqueue(id_, kSystemDevice, InputEventType::file_drop, std::move(payload));
    }

    [[nodiscard]] HCURSOR cursor_handle() const noexcept {
        LPCWSTR resource = IDC_ARROW;
        switch (cursor_) {
        case CursorShape::arrow:
            resource = IDC_ARROW;
            break;
        case CursorShape::hand:
            resource = IDC_HAND;
            break;
        case CursorShape::text:
            resource = IDC_IBEAM;
            break;
        case CursorShape::crosshair:
            resource = IDC_CROSS;
            break;
        case CursorShape::resize_horizontal:
            resource = IDC_SIZEWE;
            break;
        case CursorShape::resize_vertical:
            resource = IDC_SIZENS;
            break;
        }
        return LoadCursorW(nullptr, resource);
    }

    Win32Application& application_;
    WindowId id_{0};
    WindowDescription description_{};
    HWND hwnd_{nullptr};
    WindowState state_{};
    CursorShape cursor_{CursorShape::arrow};
    bool pointer_inside_{false};
    char32_t pending_high_surrogate_{0};
};

ResultValue<std::unique_ptr<Window>> Win32Application::create_window(const WindowDescription& description) {
    if (!ready()) return {{ErrorCode::unavailable, initialization_error_}, {}};
    if (description.extent.width == 0U || description.extent.height == 0U) {
        return {{ErrorCode::invalid_argument, "platform window extent must be non-zero"}, {}};
    }
    if (description.extent.width > static_cast<std::uint32_t>(std::numeric_limits<int>::max()) ||
        description.extent.height > static_cast<std::uint32_t>(std::numeric_limits<int>::max())) {
        return {{ErrorCode::invalid_argument, "platform window extent exceeds Win32 limits"}, {}};
    }

    auto window = std::unique_ptr<Win32Window>(new Win32Window(*this, next_window_id_++, description));
    RECT frame{0, 0, static_cast<LONG>(description.extent.width), static_cast<LONG>(description.extent.height)};
    (void)AdjustWindowRectEx(&frame, WS_OVERLAPPEDWINDOW, FALSE, 0);
    const HWND hwnd = CreateWindowExW(WS_EX_APPWINDOW, kWindowClassName, utf8_to_wide(description.title).c_str(),
                                      WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, frame.right - frame.left,
                                      frame.bottom - frame.top, nullptr, nullptr, instance_, window.get());
    if (hwnd == nullptr) return {{ErrorCode::unavailable, win32_error("CreateWindowExW")}, {}};
    window->attach(hwnd);
    register_window(hwnd, window.get());
    DragAcceptFiles(hwnd, TRUE);

    if (!register_raw_input(hwnd)) {
        unregister_window(hwnd);
        DestroyWindow(hwnd);
        return {{ErrorCode::unavailable, win32_error("RegisterRawInputDevices")}, {}};
    }

    if (description.visible) {
        ShowWindow(hwnd, SW_SHOW);
        UpdateWindow(hwnd);
    }
    window->attach(hwnd);
    return {{}, std::unique_ptr<Window>(std::move(window))};
}

bool Win32Application::register_raw_input(HWND window) noexcept {
    RAWINPUTDEVICE devices[1]{};
    devices[0].usUsagePage = 0x01;
    devices[0].usUsage = 0x02;
    devices[0].dwFlags = RIDEV_INPUTSINK;
    devices[0].hwndTarget = window;
    return RegisterRawInputDevices(devices, 1, sizeof(RAWINPUTDEVICE)) != FALSE;
}

void Win32Application::handle_raw_input(HWND window, LPARAM l_param) {
    UINT size = 0;
    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(l_param), RID_INPUT, nullptr, &size,
                        sizeof(RAWINPUTHEADER)) == static_cast<UINT>(-1) ||
        size == 0U || size > 64U * 1024U) {
        return;
    }
    std::vector<std::byte> bytes(size);
    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(l_param), RID_INPUT, bytes.data(), &size,
                        sizeof(RAWINPUTHEADER)) == static_cast<UINT>(-1)) {
        return;
    }
    const auto* raw = reinterpret_cast<const RAWINPUT*>(bytes.data());
    const auto found = windows_.find(window);
    if (found == windows_.end()) return;
    const WindowId window_id = found->second->id();
    const DeviceId device = raw->header.hDevice == nullptr
                                ? kSystemDevice
                                : static_cast<DeviceId>(reinterpret_cast<std::uintptr_t>(raw->header.hDevice));
    if (raw->header.dwType == RIM_TYPEMOUSE) {
        const RAWMOUSE& mouse = raw->data.mouse;
        if (mouse.lLastX != 0 || mouse.lLastY != 0) {
            const POINT point = client_pointer(window);
            enqueue(window_id, device, InputEventType::pointer_move,
                    PointerInput{static_cast<float>(point.x), static_cast<float>(point.y),
                                 static_cast<float>(mouse.lLastX), static_cast<float>(mouse.lLastY), 0});
        }
        return;
    }
    // Keyboard transitions come from WM_KEYDOWN/UP in the owning window
    // procedure. Keeping one keyboard path avoids duplicate presses from the
    // paired raw-input and translated-message streams; raw input remains
    // enabled for high-resolution mouse motion.
}

void Win32Application::on_window_destroyed(HWND window) {
    const auto found = windows_.find(window);
    if (found != windows_.end()) {
        found->second->state_.close_requested = true;
        windows_.erase(found);
    }
    if (windows_.empty()) {
        exit_requested_ = true;
        PostQuitMessage(0);
    }
}

LRESULT CALLBACK Win32Application::window_proc(HWND window, UINT message, WPARAM w_param, LPARAM l_param) {
    Win32Window* value = reinterpret_cast<Win32Window*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(l_param);
        value = static_cast<Win32Window*>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(value));
        value->attach(window);
    }
    if (value == nullptr) return DefWindowProcW(window, message, w_param, l_param);
    const LRESULT result = value->handle_message(message, w_param, l_param);
    if (message == WM_NCDESTROY) SetWindowLongPtrW(window, GWLP_USERDATA, 0);
    return result;
}

} // namespace

namespace detail {

ResultValue<std::unique_ptr<Application>> create_native_application(const ApplicationConfig& config) {
    auto application = std::unique_ptr<Win32Application>(new Win32Application(config));
    if (!application->ready()) return {{ErrorCode::unavailable, application->initialization_error()}, {}};
    return {{}, std::unique_ptr<Application>(std::move(application))};
}

} // namespace detail

} // namespace vanta::platform
