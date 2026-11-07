// Physarum 3D - the native Win32 viewer: window, input, OpenGL context and main loop.
//
// Two render modes:
//   Volume  (default) - ray-marches the trail field as a glowing volume with
//                       gradient-based shading, so the veins read as 3D tubes.
//   Points            - draws the agents as additive sprites (fallback / compare).
//
// No GLFW/GLAD: the solution builds in Visual Studio with no external dependencies.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>

#include "gl_api.hpp"
#include "mat4.hpp"
#include "physarum.hpp"
#include "renderer.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstdint>
#include <exception>
#include <format>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

// ---- OpenGL ----

// WGL_ARB_create_context, WGL_ARB_create_context_profile, WGL_EXT_swap_control.
constexpr int WGL_CONTEXT_MAJOR_VERSION_ARB = 0x2091;
constexpr int WGL_CONTEXT_MINOR_VERSION_ARB = 0x2092;
constexpr int WGL_CONTEXT_PROFILE_MASK_ARB = 0x9126;
constexpr int WGL_CONTEXT_CORE_PROFILE_BIT_ARB = 0x0001;
using CreateContextAttribsARB = HGLRC(WINAPI*)(HDC, HGLRC, const int*);
using SwapIntervalEXT = BOOL(WINAPI*)(int);

// wglGetProcAddress has the functions newer than OpenGL 1.1, opengl32.dll exports the
// rest. Some drivers return small sentinel values instead of null for unknown names.
void* getProcAddress(const char* name) {
    void* address = std::bit_cast<void*>(wglGetProcAddress(name));
    if (const auto bits = std::bit_cast<std::intptr_t>(address); bits >= -1 && bits <= 3) {
        static const HMODULE openGl = GetModuleHandleW(L"opengl32.dll");
        address = std::bit_cast<void*>(GetProcAddress(openGl, name));
    }
    return address;
}

// An OpenGL 3.3 core profile context on a window, with vsync; current while it lives.
class GlContext {
public:
    explicit GlContext(HWND window) : window_(window) {
        try {
            create();
        } catch (...) {
            release();
            throw;
        }
    }
    ~GlContext() { release(); }

    GlContext(const GlContext&) = delete;
    GlContext& operator=(const GlContext&) = delete;

    void swapBuffers() const { SwapBuffers(dc_); }

private:
    void create() {
        dc_ = GetDC(window_);
        const PIXELFORMATDESCRIPTOR format{
            .nSize = sizeof(PIXELFORMATDESCRIPTOR),
            .nVersion = 1,
            .dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER,
            .iPixelType = PFD_TYPE_RGBA,
            .cColorBits = 32,
            .iLayerType = PFD_MAIN_PLANE,
        };
        const int formatIndex = dc_ ? ChoosePixelFormat(dc_, &format) : 0;
        if (!formatIndex || !SetPixelFormat(dc_, formatIndex, &format))
            throw std::runtime_error("The window has no pixel format for OpenGL.");

        // The function that makes a core profile context can only be looked up with a
        // context current: a legacy one, just for that.
        const int attributes[] = {WGL_CONTEXT_MAJOR_VERSION_ARB, 3, WGL_CONTEXT_MINOR_VERSION_ARB, 3,
                                  WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB, 0};
        if (const HGLRC legacy = wglCreateContext(dc_)) {
            if (wglMakeCurrent(dc_, legacy)) {
                if (const auto createContext = std::bit_cast<CreateContextAttribsARB>(wglGetProcAddress("wglCreateContextAttribsARB")))
                    context_ = createContext(dc_, nullptr, attributes);
                wglMakeCurrent(nullptr, nullptr);
            }
            wglDeleteContext(legacy);
        }
        if (!context_ || !wglMakeCurrent(dc_, context_))
            throw std::runtime_error("OpenGL 3.3 is not available. The viewer needs real GPU drivers "
                                     "(it doesn't work over Remote Desktop).");

        if (const char* missing = gl::load(getProcAddress))
            throw std::runtime_error(std::format("The graphics driver lacks {}.", missing));
        if (const auto swapInterval = std::bit_cast<SwapIntervalEXT>(wglGetProcAddress("wglSwapIntervalEXT")))
            swapInterval(1);
    }

    void release() {
        if (context_) {
            wglMakeCurrent(nullptr, nullptr);
            wglDeleteContext(context_);
            context_ = nullptr;
        }
        if (dc_) {
            ReleaseDC(window_, dc_);
            dc_ = nullptr;
        }
    }

    HWND window_;
    HDC dc_ = nullptr;
    HGLRC context_ = nullptr;
};

// ---- The viewer ----

struct Viewer {
    HWND window = nullptr;
    Physarum sim{PhysarumParams{}};
    std::unique_ptr<GlContext> context;
    std::unique_ptr<Renderer> renderer;
    std::uint64_t simVersion = 0;   // changes with the simulation, for the renderer's uploads

    OrbitCamera camera;
    VolumeStyle style;
    bool volumeMode = true;
    bool showHud = true;
    bool paused = false;
    int substeps = 1;               // simulation steps per frame

    bool dragging = false;
    POINT lastMouse{};
    UINT dpi = USER_DEFAULT_SCREEN_DPI;

    double fps = 0;
    int frames = 0;
    std::chrono::steady_clock::time_point fpsSince = std::chrono::steady_clock::now();
};

std::vector<std::string> hudLines(const Viewer& v) {
    return {
        "Physarum 3D",
        std::format("fps {:.0f}", v.fps),
        v.volumeMode
            ? std::format("volume  {}^3  steps {}  exp {:.1f}  shade {}", v.sim.gridSize(), v.style.raySteps,
                          v.style.exposure, v.style.shade ? "on" : "off")
            : std::format("points  {:.1f}M agents", static_cast<double>(v.sim.agentCount()) / 1e6),
        std::format("speed x{}{}", v.substeps, v.paused ? "   [PAUSED]" : ""),
        "",
        "V / P    volume / points",
        "L        shading on / off",
        "[ / ]    exposure",
        "- / =    ray steps",
        "up / dn  sim speed",
        "space    pause",
        "H        hide UI",
        "R        reset",
        "drag / wheel  orbit / zoom",
        "esc      quit",
    };
}

std::wstring windowTitle(const Viewer& v) {
    const wchar_t* paused = v.paused ? L"  [PAUSED]" : L"";
    return v.volumeMode
        ? std::format(L"Physarum 3D  |  volume  |  {}^3  |  {:.0f} fps  |  steps {}  exp {:.1f}  x{}{}",
                      v.sim.gridSize(), v.fps, v.style.raySteps, v.style.exposure, v.substeps, paused)
        : std::format(L"Physarum 3D  |  points  |  {} agents  |  {:.0f} fps  |  x{}{}",
                      v.sim.agentCount(), v.fps, v.substeps, paused);
}

void renderFrame(Viewer& v) {
    if (!v.renderer)
        return;
    if (!v.paused) {
        for (int i = 0; i < v.substeps; ++i)
            v.sim.step();
        ++v.simVersion;
    }

    v.renderer->clear();
    if (v.volumeMode)
        v.renderer->drawVolume(v.sim.field(), v.simVersion, v.camera, v.style);
    else
        v.renderer->drawAgents(v.sim, v.simVersion, v.camera);
    if (v.showHud)
        v.renderer->drawHud(hudLines(v), static_cast<float>(v.dpi) / USER_DEFAULT_SCREEN_DPI);
    v.context->swapBuffers();

    ++v.frames;
    const auto now = std::chrono::steady_clock::now();
    if (const double seconds = std::chrono::duration<double>(now - v.fpsSince).count(); seconds >= 0.5) {
        v.fps = v.frames / seconds;
        v.frames = 0;
        v.fpsSince = now;
        SetWindowTextW(v.window, windowTitle(v).c_str());
    }
}

LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto* viewer = reinterpret_cast<Viewer*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!viewer)
        return DefWindowProcW(window, message, wParam, lParam);
    Viewer& v = *viewer;

    switch (message) {
    case WM_SIZE: {
        const int width = std::max(1, static_cast<int>(LOWORD(lParam)));
        const int height = std::max(1, static_cast<int>(HIWORD(lParam)));
        v.camera.aspect = static_cast<float>(width) / static_cast<float>(height);
        if (v.renderer)
            v.renderer->resize(width, height);
        return 0;
    }

    case WM_PAINT:   // also comes while the window is resized, when the main loop waits
        renderFrame(v);
        ValidateRect(window, nullptr);
        return 0;

    case WM_DPICHANGED: {   // moved to a display with another scale
        v.dpi = HIWORD(wParam);
        const RECT& suggested = *reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(window, nullptr, suggested.left, suggested.top, suggested.right - suggested.left,
                     suggested.bottom - suggested.top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }

    case WM_LBUTTONDOWN:
        v.dragging = true;
        v.lastMouse = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        SetCapture(window);
        return 0;

    case WM_LBUTTONUP:
        ReleaseCapture();   // WM_CAPTURECHANGED ends the drag
        return 0;

    case WM_CAPTURECHANGED:   // also when another window takes the mouse in the middle of a drag
        v.dragging = false;
        return 0;

    case WM_MOUSEMOVE:
        if (v.dragging) {
            const POINT mouse{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const float toLogical = static_cast<float>(USER_DEFAULT_SCREEN_DPI) / static_cast<float>(v.dpi);
            v.camera.rotate(static_cast<float>(mouse.x - v.lastMouse.x) * toLogical,
                            static_cast<float>(mouse.y - v.lastMouse.y) * toLogical);
            v.lastMouse = mouse;
        }
        return 0;

    case WM_MOUSEWHEEL:
        v.camera.zoom(static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) / WHEEL_DELTA);
        return 0;

    case WM_KEYDOWN:   // letters and special keys: by key, whatever the keyboard layout
        switch (wParam) {
        case VK_ESCAPE: DestroyWindow(window); break;
        case VK_SPACE: v.paused = !v.paused; break;
        case VK_UP: v.substeps = std::min(v.substeps + 1, 8); break;
        case VK_DOWN: v.substeps = std::max(v.substeps - 1, 1); break;
        case 'V': v.volumeMode = true; break;
        case 'P': v.volumeMode = false; break;
        case 'L': v.style.shade = !v.style.shade; break;
        case 'H': v.showHud = !v.showHud; break;
        case 'R':
            v.sim.reset();
            ++v.simVersion;
            break;
        }
        return 0;

    case WM_CHAR:   // punctuation: by the character typed, so '[' works as AltGr+8 on German keyboards too
        switch (wParam) {
        case '[': v.style.exposure = std::max(0.2f, v.style.exposure - 0.2f); break;
        case ']': v.style.exposure = std::min(8.0f, v.style.exposure + 0.2f); break;
        case '-': v.style.raySteps = std::max(24, v.style.raySteps - 16); break;
        case '=':
        case '+': v.style.raySteps = std::min(512, v.style.raySteps + 16); break;
        }
        return 0;

    case WM_DESTROY:
        v.renderer.reset();   // its OpenGL objects go while the context is still current
        v.context.reset();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand) {
    // Sharp on every display; the window size and the HUD follow each display's scale.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    // Outside the try: on an error the window, which points at the viewer, is still there.
    std::unique_ptr<Viewer> owner;
    try {
        owner = std::make_unique<Viewer>();
        Viewer& viewer = *owner;
        const float g = static_cast<float>(viewer.sim.gridSize());
        viewer.camera.target = {g * 0.5f, g * 0.5f, g * 0.5f};
        viewer.camera.distance = g * 1.7f;

        const WNDCLASSEXW windowClass{
            .cbSize = sizeof(WNDCLASSEXW),
            .style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW,   // OpenGL keeps the DC; repaint on resize
            .lpfnWndProc = windowProc,
            .hInstance = instance,
            .hCursor = LoadCursorW(nullptr, IDC_ARROW),
            .lpszClassName = L"PhysarumWindow",
        };
        if (!RegisterClassExW(&windowClass))
            throw std::runtime_error("RegisterClassEx failed.");

        viewer.window = CreateWindowExW(0, windowClass.lpszClassName, L"Physarum 3D", WS_OVERLAPPEDWINDOW,
                                        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                                        nullptr, nullptr, instance, &viewer);
        if (!viewer.window)
            throw std::runtime_error("CreateWindowEx failed.");

        // A 1280 x 800 client area at 96 dpi, scaled for the display the window is on.
        viewer.dpi = GetDpiForWindow(viewer.window);
        RECT frame{0, 0, MulDiv(1280, static_cast<int>(viewer.dpi), USER_DEFAULT_SCREEN_DPI),
                   MulDiv(800, static_cast<int>(viewer.dpi), USER_DEFAULT_SCREEN_DPI)};
        AdjustWindowRectExForDpi(&frame, WS_OVERLAPPEDWINDOW, FALSE, 0, viewer.dpi);
        SetWindowPos(viewer.window, nullptr, 0, 0, frame.right - frame.left, frame.bottom - frame.top,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);

        viewer.context = std::make_unique<GlContext>(viewer.window);
        viewer.renderer = std::make_unique<Renderer>(viewer.sim.gridSize());
        RECT client{};
        GetClientRect(viewer.window, &client);
        viewer.renderer->resize(client.right, client.bottom);
        ShowWindow(viewer.window, showCommand);

        for (;;) {
            MSG message;
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                if (message.message == WM_QUIT)
                    return static_cast<int>(message.wParam);
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            if (IsIconic(viewer.window))
                WaitMessage();   // minimized: nothing to show, so nothing to run either
            else
                renderFrame(viewer);
        }
    } catch (const std::exception& error) {
        MessageBoxA(nullptr, error.what(), "Physarum 3D", MB_ICONERROR | MB_OK);
        return 1;
    }
}
