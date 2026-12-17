#pragma once

#if defined(_WIN32)
#include "surface_gl_common.hpp"
#include "../time.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <expected>
#include <functional>
#include <string>
#include <string_view>
#include <thread>
#ifndef NOMINMAX
#define NOMINMAX 1
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN 1
#endif
#include <windows.h>
#include <windowsx.h>

namespace cfire::gfx::win32 {

namespace detail {

[[nodiscard]] inline auto utf8_to_wide(std::string_view s) -> std::wstring {
    if (s.empty()) return {};
    int needed = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) return L"cfire";
    std::wstring w(static_cast<std::size_t>(needed), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), needed);
    return w;
}

inline void enable_high_dpi() noexcept {
    if (HMODULE u32 = ::GetModuleHandleW(L"user32.dll")) {
        using SetDpiCtxFn = BOOL (WINAPI*)(HANDLE);
        auto fn = reinterpret_cast<SetDpiCtxFn>(::GetProcAddress(u32, "SetProcessDpiAwarenessContext"));
        if (fn) {
            // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 == (HANDLE)-4
            if (fn(reinterpret_cast<HANDLE>(static_cast<std::intptr_t>(-4)))) return;
        }
    }
    ::SetProcessDPIAware();
}

[[nodiscard]] inline auto query_dpi_scale(HWND hwnd) noexcept -> float {
    if (HMODULE u32 = ::GetModuleHandleW(L"user32.dll")) {
        using GetDpiWinFn = UINT (WINAPI*)(HWND);
        auto fn = reinterpret_cast<GetDpiWinFn>(::GetProcAddress(u32, "GetDpiForWindow"));
        if (fn && hwnd) {
            UINT dpi = fn(hwnd);
            if (dpi >= 72u) return static_cast<float>(dpi) / 96.0f;
        }
    }
    return 1.0f;
}

[[nodiscard]] inline auto win32_low_power() noexcept -> bool {
    SYSTEM_POWER_STATUS sps{};
    if (::GetSystemPowerStatus(&sps)) {
        return sps.SystemStatusFlag != 0;
    }
    return false;
}

inline auto load_gl_proc(HMODULE opengl32_mod, const char* name) noexcept -> void* {
    void* p = reinterpret_cast<void*>(::wglGetProcAddress(name));
    if (p == nullptr || p == reinterpret_cast<void*>(1) || p == reinterpret_cast<void*>(2) ||
        p == reinterpret_cast<void*>(3) || p == reinterpret_cast<void*>(-1)) {
        p = opengl32_mod ? reinterpret_cast<void*>(::GetProcAddress(opengl32_mod, name)) : nullptr;
    }
    return p;
}

[[nodiscard]] inline auto load_wgl_procs(HMODULE opengl32_mod) noexcept -> cfire::gfx::gl::GlProcs {
    cfire::gfx::gl::GlProcs g{};
    auto gp = [&](auto& fn, const char* n) {
        fn = reinterpret_cast<std::decay_t<decltype(fn)>>(load_gl_proc(opengl32_mod, n));
    };
    gp(g.Viewport, "glViewport");
    gp(g.ClearColor, "glClearColor");
    gp(g.Clear, "glClear");
    gp(g.Enable, "glEnable");
    gp(g.BlendFuncSeparate, "glBlendFuncSeparate");
    gp(g.GenTextures, "glGenTextures");
    gp(g.DeleteTextures, "glDeleteTextures");
    gp(g.ActiveTexture, "glActiveTexture");
    gp(g.BindTexture, "glBindTexture");
    gp(g.TexParameteri, "glTexParameteri");
    gp(g.PixelStorei, "glPixelStorei");
    gp(g.TexImage2D, "glTexImage2D");
    gp(g.TexSubImage2D, "glTexSubImage2D");
    gp(g.GenVertexArrays, "glGenVertexArrays");
    gp(g.DeleteVertexArrays, "glDeleteVertexArrays");
    gp(g.BindVertexArray, "glBindVertexArray");
    gp(g.GenBuffers, "glGenBuffers");
    gp(g.DeleteBuffers, "glDeleteBuffers");
    gp(g.BindBuffer, "glBindBuffer");
    gp(g.BufferData, "glBufferData");
    gp(g.BufferSubData, "glBufferSubData");
    gp(g.EnableVertexAttribArray, "glEnableVertexAttribArray");
    gp(g.VertexAttribPointer, "glVertexAttribPointer");
    gp(g.VertexAttribIPointer, "glVertexAttribIPointer");
    gp(g.VertexAttribDivisor, "glVertexAttribDivisor");
    gp(g.CreateShader, "glCreateShader");
    gp(g.DeleteShader, "glDeleteShader");
    gp(g.ShaderSource, "glShaderSource");
    gp(g.CompileShader, "glCompileShader");
    gp(g.GetShaderiv, "glGetShaderiv");
    gp(g.CreateProgram, "glCreateProgram");
    gp(g.DeleteProgram, "glDeleteProgram");
    gp(g.AttachShader, "glAttachShader");
    gp(g.LinkProgram, "glLinkProgram");
    gp(g.GetProgramiv, "glGetProgramiv");
    gp(g.UseProgram, "glUseProgram");
    gp(g.GetUniformLocation, "glGetUniformLocation");
    gp(g.Uniform1i, "glUniform1i");
    gp(g.Uniform1f, "glUniform1f");
    gp(g.Uniform2f, "glUniform2f");
    gp(g.DrawArraysInstanced, "glDrawArraysInstanced");
    return g;
}

struct Win32Host {
    HWND hwnd = nullptr;
    std::atomic<bool> running{false};
    bool left_down = false;
    float last_x = 0.0f;
    float last_y = 0.0f;
    float width_pt = 430.0f;
    float height_pt = 932.0f;
    float scale = 1.0f;

    using PushInputFn = void (*)(std::int32_t kind, float x, float y, float dx, float dy, std::int32_t key);
    using MetricsFn = void (*)(float w_pt, float h_pt, float scale, bool low_power);
    PushInputFn push_input = nullptr;
    MetricsFn set_metrics = nullptr;
};

inline auto host() noexcept -> Win32Host& {
    static Win32Host h{};
    return h;
}

inline LRESULT CALLBACK win32_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto& h = host();
    switch (msg) {
        case WM_CLOSE:
        case WM_DESTROY:
            h.running.store(false, std::memory_order_relaxed);
            ::PostQuitMessage(0);
            return 0;
        case WM_SIZE: {
            RECT rc{};
            ::GetClientRect(hwnd, &rc);
            h.scale = query_dpi_scale(hwnd);
            h.width_pt = std::max(1.0f, static_cast<float>(rc.right - rc.left) / h.scale);
            h.height_pt = std::max(1.0f, static_cast<float>(rc.bottom - rc.top) / h.scale);
            if (h.set_metrics) h.set_metrics(h.width_pt, h.height_pt, h.scale, win32_low_power());
            return 0;
        }
        case WM_LBUTTONDOWN: {
            ::SetCapture(hwnd);
            h.left_down = true;
            float x = static_cast<float>(GET_X_LPARAM(lp)) / h.scale;
            float y = static_cast<float>(GET_Y_LPARAM(lp)) / h.scale;
            h.last_x = x;
            h.last_y = y;
            if (h.push_input) h.push_input(1, x, y, 0.0f, 0.0f, 0);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (h.left_down) {
                float x = static_cast<float>(GET_X_LPARAM(lp)) / h.scale;
                float y = static_cast<float>(GET_Y_LPARAM(lp)) / h.scale;
                float dx = x - h.last_x;
                float dy = y - h.last_y;
                h.last_x = x;
                h.last_y = y;
                if (h.push_input) h.push_input(2, x, y, dx, dy, 0);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            if (h.left_down) {
                ::ReleaseCapture();
                h.left_down = false;
                float x = static_cast<float>(GET_X_LPARAM(lp)) / h.scale;
                float y = static_cast<float>(GET_Y_LPARAM(lp)) / h.scale;
                if (h.push_input) h.push_input(3, x, y, 0.0f, 0.0f, 0);
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ::ScreenToClient(hwnd, &pt);
            float dy = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wp)) * (12.0f / static_cast<float>(WHEEL_DELTA));
            if (h.push_input) h.push_input(7, static_cast<float>(pt.x) / h.scale, static_cast<float>(pt.y) / h.scale, 0.0f, dy, 0);
            return 0;
        }
        case WM_KEYDOWN: {
            if (h.push_input) h.push_input(5, 0.0f, 0.0f, 0.0f, 0.0f, static_cast<std::int32_t>(wp));
            return 0;
        }
        case WM_KEYUP: {
            if (h.push_input) h.push_input(6, 0.0f, 0.0f, 0.0f, 0.0f, static_cast<std::int32_t>(wp));
            return 0;
        }
        default:
            return ::DefWindowProcW(hwnd, msg, wp, lp);
    }
}

} // namespace detail

[[nodiscard]] inline auto is_supported() noexcept -> bool {
    const char* hl = std::getenv("CFIRE_HEADLESS_TEST");
    if (hl != nullptr && std::string_view(hl) == "1") return false;
    if (::GetSystemMetrics(SM_CMONITORS) <= 0) return false;
    HMODULE ogl = ::LoadLibraryW(L"opengl32.dll");
    if (!ogl) return false;
    ::FreeLibrary(ogl);
    return true;
}

[[nodiscard]] inline auto is_low_power() noexcept -> bool {
    return detail::win32_low_power();
}

inline void wake_loop() noexcept {
    if (HWND hwnd = detail::host().hwnd) {
        ::PostMessageW(hwnd, WM_APP + 1, 0, 0);
    }
}

template <typename PullFrameFn, typename SyncAtlasFn, typename LookupTexFn, typename LookupCustomFn, typename ShouldWaitFn>
[[nodiscard]] inline auto run_window(
    std::string_view title,
    std::int32_t width,
    std::int32_t height,
    detail::Win32Host::PushInputFn push_input_cb,
    detail::Win32Host::MetricsFn set_metrics_cb,
    std::function<void(float)> on_frame,
    std::function<void(bool)> on_lifecycle,
    PullFrameFn&& pull_frame,
    SyncAtlasFn&& sync_atlas,
    LookupTexFn&& lookup_tex,
    LookupCustomFn&& lookup_custom,
    ShouldWaitFn&& desired_fps_fn
) -> std::expected<void, cfire::Error> {
    if (!is_supported()) {
        return cfire::make_error("surface.run: Win32 OpenGL display is unavailable in this session");
    }

    detail::enable_high_dpi();
    HMODULE ogl = ::LoadLibraryW(L"opengl32.dll");
    if (!ogl) {
        return cfire::make_error("surface.run: failed to load opengl32.dll");
    }

    HINSTANCE hinst = ::GetModuleHandleW(nullptr);
    const wchar_t* cls_name = L"CfireSurfaceWinClass";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = detail::win32_wnd_proc;
    wc.hInstance = hinst;
    wc.hCursor = ::LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)); // IDC_ARROW
    wc.lpszClassName = cls_name;
    ::RegisterClassExW(&wc);

    std::wstring wtitle = detail::utf8_to_wide(title);
    int w_req = width > 0 ? width : 430;
    int h_req = height > 0 ? height : 932;

    // Bootstrap dummy window for WGL_ARB_create_context
    HWND dummy = ::CreateWindowExW(0, cls_name, L"", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr, hinst, nullptr);
    using WglCreateCtxAttribsFn = HGLRC (WINAPI*)(HDC, HGLRC, const int*);
    WglCreateCtxAttribsFn fn_wgl_attribs = nullptr;
    if (dummy) {
        HDC ddc = ::GetDC(dummy);
        PIXELFORMATDESCRIPTOR pfd{};
        pfd.nSize = sizeof(pfd);
        pfd.nVersion = 1;
        pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        pfd.iPixelType = PFD_TYPE_RGBA;
        pfd.cColorBits = 32;
        int pf = ::ChoosePixelFormat(ddc, &pfd);
        if (pf > 0 && ::SetPixelFormat(ddc, pf, &pfd)) {
            if (HGLRC drc = ::wglCreateContext(ddc)) {
                ::wglMakeCurrent(ddc, drc);
                fn_wgl_attribs = reinterpret_cast<WglCreateCtxAttribsFn>(::wglGetProcAddress("wglCreateContextAttribsARB"));
                ::wglMakeCurrent(nullptr, nullptr);
                ::wglDeleteContext(drc);
            }
        }
        ::ReleaseDC(dummy, ddc);
        ::DestroyWindow(dummy);
    }

    RECT wr{0, 0, w_req, h_req};
    ::AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = ::CreateWindowExW(
        0, cls_name, wtitle.c_str(), WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top,
        nullptr, nullptr, hinst, nullptr
    );
    if (!hwnd) {
        ::FreeLibrary(ogl);
        return cfire::make_error("surface.run: CreateWindowExW failed");
    }

    HDC hdc = ::GetDC(hwnd);
    PIXELFORMATDESCRIPTOR pfd{};
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cAlphaBits = 8;
    int pf = ::ChoosePixelFormat(hdc, &pfd);
    if (pf <= 0 || !::SetPixelFormat(hdc, pf, &pfd)) {
        ::ReleaseDC(hwnd, hdc);
        ::DestroyWindow(hwnd);
        ::FreeLibrary(ogl);
        return cfire::make_error("surface.run: failed to select Win32 OpenGL pixel format");
    }

    HGLRC hglrc = nullptr;
    if (fn_wgl_attribs) {
        static constexpr int kAttribs[] = {
            0x2091, 3, // WGL_CONTEXT_MAJOR_VERSION_ARB
            0x2092, 3, // WGL_CONTEXT_MINOR_VERSION_ARB
            0x9126, 1, // WGL_CONTEXT_PROFILE_MASK_ARB = CORE
            0
        };
        hglrc = fn_wgl_attribs(hdc, nullptr, kAttribs);
    }
    if (!hglrc) {
        hglrc = ::wglCreateContext(hdc);
    }
    if (!hglrc || !::wglMakeCurrent(hdc, hglrc)) {
        if (hglrc) ::wglDeleteContext(hglrc);
        ::ReleaseDC(hwnd, hdc);
        ::DestroyWindow(hwnd);
        ::FreeLibrary(ogl);
        return cfire::make_error("surface.run: failed to create/activate OpenGL 3.3 Core context");
    }

    cfire::gfx::gl::GlRenderer renderer{};
    if (!renderer.init(detail::load_wgl_procs(ogl))) {
        renderer.destroy();
        ::wglMakeCurrent(nullptr, nullptr);
        ::wglDeleteContext(hglrc);
        ::ReleaseDC(hwnd, hdc);
        ::DestroyWindow(hwnd);
        ::FreeLibrary(ogl);
        return cfire::make_error("surface.run: OpenGL 3.3 Core shaders unavailable on this GPU driver");
    }

    auto& h = detail::host();
    h.hwnd = hwnd;
    h.push_input = push_input_cb;
    h.set_metrics = set_metrics_cb;
    h.scale = detail::query_dpi_scale(hwnd);
    RECT crc{};
    ::GetClientRect(hwnd, &crc);
    h.width_pt = std::max(1.0f, static_cast<float>(crc.right - crc.left) / h.scale);
    h.height_pt = std::max(1.0f, static_cast<float>(crc.bottom - crc.top) / h.scale);
    if (h.set_metrics) h.set_metrics(h.width_pt, h.height_pt, h.scale, detail::win32_low_power());
    h.running.store(true, std::memory_order_relaxed);

    if (on_lifecycle) on_lifecycle(true);

    std::int64_t last_us = cfire::time::now_us();
    while (h.running.load(std::memory_order_relaxed)) {
        int fps = desired_fps_fn();
        if (fps <= 0) {
            MSG msg{};
            if (::GetMessageW(&msg, nullptr, 0, 0) <= 0) {
                h.running.store(false, std::memory_order_relaxed);
                break;
            }
            ::TranslateMessage(&msg);
            ::DispatchMessageW(&msg);
            while (::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) h.running.store(false, std::memory_order_relaxed);
                ::TranslateMessage(&msg);
                ::DispatchMessageW(&msg);
            }
        } else {
            MSG msg{};
            while (::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) h.running.store(false, std::memory_order_relaxed);
                ::TranslateMessage(&msg);
                ::DispatchMessageW(&msg);
            }
        }
        if (!h.running.load(std::memory_order_relaxed)) break;

        std::int64_t now_us = cfire::time::now_us();
        float dt = std::clamp(static_cast<float>(now_us - last_us) / 1000000.0f, 1.0f / 240.0f, 0.1f);
        last_us = now_us;

        if (on_frame) on_frame(dt);
        pull_frame([&](cfire::gfx::Color clear_col, float time_sec, std::span<const cfire::gfx::DrawCmd> cmds) {
            sync_atlas(renderer);
            renderer.render_frame(
                h.width_pt, h.height_pt, h.scale, time_sec, clear_col, cmds, lookup_tex, lookup_custom
            );
        });
        ::SwapBuffers(hdc);

        fps = desired_fps_fn();
        if (fps > 0) {
            std::int64_t budget_ms = std::max<std::int64_t>(4, 1000 / std::min(fps, detail::win32_low_power() ? 60 : 120));
            std::this_thread::sleep_for(std::chrono::milliseconds(budget_ms / 2));
        }
    }

    if (on_lifecycle) on_lifecycle(false);
    renderer.destroy();
    h.hwnd = nullptr;
    ::wglMakeCurrent(nullptr, nullptr);
    ::wglDeleteContext(hglrc);
    ::ReleaseDC(hwnd, hdc);
    ::DestroyWindow(hwnd);
    ::FreeLibrary(ogl);
    return {};
}

} // namespace cfire::gfx::win32
#endif
