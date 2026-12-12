#pragma once

#if defined(__linux__)
#include "surface_gl_common.hpp"
#include "../time.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <expected>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <sys/select.h>
#include <unistd.h>

namespace cfire::gfx::xlinux {

namespace detail {

using DisplayPtr = void*;
using WindowId = unsigned long;
using AtomId = unsigned long;
using GLXContextPtr = void*;

struct XVisualInfoMin {
    void* visual;
    unsigned long visualid;
    int screen;
    int depth;
    int c_class;
    unsigned long red_mask;
    unsigned long green_mask;
    unsigned long blue_mask;
    int colormap_size;
    int bits_per_rgb;
};

struct XSetWindowAttributesMin {
    unsigned long background_pixmap;
    unsigned long background_pixel;
    unsigned long border_pixmap;
    unsigned long border_pixel;
    int bit_gravity;
    int win_gravity;
    int backing_store;
    unsigned long backing_planes;
    unsigned long backing_pixel;
    int save_under;
    long event_mask;
    long do_not_propagate_mask;
    int override_redirect;
    unsigned long colormap;
    unsigned long cursor;
};

// Standard X11 LP64 prefix layouts matching <X11/Xlib.h>
struct XPointerEventPrefix {
    int type;
    unsigned long serial;
    int send_event;
    void* display;
    WindowId window;
    WindowId root;
    WindowId subwindow;
    unsigned long time;
    int x;
    int y;
    int x_root;
    int y_root;
    unsigned int state;
    unsigned int detail;
};

struct XConfigureEventPrefix {
    int type;
    unsigned long serial;
    int send_event;
    void* display;
    WindowId event;
    WindowId window;
    int x;
    int y;
    int width;
    int height;
};

struct XClientMessageEventPrefix {
    int type;
    unsigned long serial;
    int send_event;
    void* display;
    WindowId window;
    AtomId message_type;
    int format;
    union {
        char b[20];
        short s[10];
        long l[5];
    } data;
};

union XEventBuf {
    int type;
    XPointerEventPrefix ptr;
    XConfigureEventPrefix cfg;
    XClientMessageEventPrefix cmsg;
    long pad[24];
};

inline constexpr int kKeyPress = 2;
inline constexpr int kKeyRelease = 3;
inline constexpr int kButtonPress = 4;
inline constexpr int kButtonRelease = 5;
inline constexpr int kMotionNotify = 6;
inline constexpr int kConfigureNotify = 22;
inline constexpr int kClientMessage = 33;

inline constexpr long kEventMask =
    (1L << 0) |  // KeyPressMask
    (1L << 1) |  // KeyReleaseMask
    (1L << 2) |  // ButtonPressMask
    (1L << 3) |  // ButtonReleaseMask
    (1L << 13) | // ButtonMotionMask
    (1L << 17);  // StructureNotifyMask

[[nodiscard]] inline auto load_glx_procs(
    void* libgl,
    void* (*fn_get_proc)(const unsigned char*)
) noexcept -> cfire::gfx::gl::GlProcs {
    cfire::gfx::gl::GlProcs g{};
    auto gp = [&](auto& fn, const char* name) {
        void* p = fn_get_proc ? fn_get_proc(reinterpret_cast<const unsigned char*>(name)) : nullptr;
        if (!p && libgl) p = ::dlsym(libgl, name);
        fn = reinterpret_cast<std::decay_t<decltype(fn)>>(p);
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

} // namespace detail

[[nodiscard]] inline auto is_supported() noexcept -> bool {
    const char* hl = std::getenv("CFIRE_HEADLESS_TEST");
    if (hl != nullptr && std::string_view(hl) == "1") return false;
    const char* disp = std::getenv("DISPLAY");
    if (!disp || disp[0] == '\0') return false;

    void* x11 = ::dlopen("libX11.so.6", RTLD_LAZY);
    if (!x11) return false;
    void* libgl = ::dlopen("libGL.so.1", RTLD_LAZY);
    if (!libgl) {
        ::dlclose(x11);
        return false;
    }
    using OpenDisplayFn = void* (*)(const char*);
    using CloseDisplayFn = int (*)(void*);
    auto fn_open = reinterpret_cast<OpenDisplayFn>(::dlsym(x11, "XOpenDisplay"));
    auto fn_close = reinterpret_cast<CloseDisplayFn>(::dlsym(x11, "XCloseDisplay"));
    bool ok = false;
    if (fn_open && fn_close) {
        if (void* d = fn_open(nullptr)) {
            ok = true;
            fn_close(d);
        }
    }
    ::dlclose(libgl);
    ::dlclose(x11);
    return ok;
}

template <typename PullFrameFn, typename SyncAtlasFn, typename LookupTexFn, typename LookupCustomFn, typename ShouldWaitFn>
[[nodiscard]] inline auto run_window(
    std::string_view title,
    std::int32_t width,
    std::int32_t height,
    void (*push_input_cb)(std::int32_t, float, float, float, float, std::int32_t),
    void (*set_metrics_cb)(float, float, float, bool),
    std::function<void(float)> on_frame,
    std::function<void(bool)> on_lifecycle,
    PullFrameFn&& pull_frame,
    SyncAtlasFn&& sync_atlas,
    LookupTexFn&& lookup_tex,
    LookupCustomFn&& lookup_custom,
    ShouldWaitFn&& desired_fps_fn
) -> std::expected<void, cfire::Error> {
    const char* hl = std::getenv("CFIRE_HEADLESS_TEST");
    if (hl != nullptr && std::string_view(hl) == "1") {
        return cfire::make_error("surface.run: unavailable when CFIRE_HEADLESS_TEST=1");
    }
    const char* disp = std::getenv("DISPLAY");
    if (!disp || disp[0] == '\0') {
        return cfire::make_error("surface.run: X11 DISPLAY environment variable is unset");
    }

    void* x11 = ::dlopen("libX11.so.6", RTLD_LAZY);
    void* libgl = ::dlopen("libGL.so.1", RTLD_LAZY);
    if (!x11 || !libgl) {
        if (libgl) ::dlclose(libgl);
        if (x11) ::dlclose(x11);
        return cfire::make_error("surface.run: libX11.so.6 or libGL.so.1 not available");
    }

    using OpenDisplayFn = detail::DisplayPtr (*)(const char*);
    using CloseDisplayFn = int (*)(detail::DisplayPtr);
    using DefaultScreenFn = int (*)(detail::DisplayPtr);
    using RootWindowFn = detail::WindowId (*)(detail::DisplayPtr, int);
    using CreateColormapFn = unsigned long (*)(detail::DisplayPtr, detail::WindowId, void*, int);
    using CreateWindowFn = detail::WindowId (*)(detail::DisplayPtr, detail::WindowId, int, int, unsigned int, unsigned int, unsigned int, int, unsigned int, void*, unsigned long, detail::XSetWindowAttributesMin*);
    using MapWindowFn = int (*)(detail::DisplayPtr, detail::WindowId);
    using StoreNameFn = int (*)(detail::DisplayPtr, detail::WindowId, const char*);
    using InternAtomFn = detail::AtomId (*)(detail::DisplayPtr, const char*, int);
    using SetWMProtocolsFn = int (*)(detail::DisplayPtr, detail::WindowId, detail::AtomId*, int);
    using PendingFn = int (*)(detail::DisplayPtr);
    using NextEventFn = int (*)(detail::DisplayPtr, detail::XEventBuf*);
    using ConnectionNumberFn = int (*)(detail::DisplayPtr);
    using DestroyWindowFn = int (*)(detail::DisplayPtr, detail::WindowId);
    using FreeFn = int (*)(void*);

    using GlxChooseVisualFn = detail::XVisualInfoMin* (*)(detail::DisplayPtr, int, int*);
    using GlxCreateContextFn = detail::GLXContextPtr (*)(detail::DisplayPtr, detail::XVisualInfoMin*, detail::GLXContextPtr, int);
    using GlxMakeCurrentFn = int (*)(detail::DisplayPtr, detail::WindowId, detail::GLXContextPtr);
    using GlxDestroyContextFn = void (*)(detail::DisplayPtr, detail::GLXContextPtr);
    using GlxSwapBuffersFn = void (*)(detail::DisplayPtr, detail::WindowId);
    using GlxGetProcFn = void* (*)(const unsigned char*);

    auto fn_open = reinterpret_cast<OpenDisplayFn>(::dlsym(x11, "XOpenDisplay"));
    auto fn_close = reinterpret_cast<CloseDisplayFn>(::dlsym(x11, "XCloseDisplay"));
    auto fn_screen = reinterpret_cast<DefaultScreenFn>(::dlsym(x11, "XDefaultScreen"));
    auto fn_root = reinterpret_cast<RootWindowFn>(::dlsym(x11, "XRootWindow"));
    auto fn_cmap = reinterpret_cast<CreateColormapFn>(::dlsym(x11, "XCreateColormap"));
    auto fn_create_win = reinterpret_cast<CreateWindowFn>(::dlsym(x11, "XCreateWindow"));
    auto fn_map = reinterpret_cast<MapWindowFn>(::dlsym(x11, "XMapWindow"));
    auto fn_name = reinterpret_cast<StoreNameFn>(::dlsym(x11, "XStoreName"));
    auto fn_atom = reinterpret_cast<InternAtomFn>(::dlsym(x11, "XInternAtom"));
    auto fn_wm_proto = reinterpret_cast<SetWMProtocolsFn>(::dlsym(x11, "XSetWMProtocols"));
    auto fn_pending = reinterpret_cast<PendingFn>(::dlsym(x11, "XPending"));
    auto fn_next_ev = reinterpret_cast<NextEventFn>(::dlsym(x11, "XNextEvent"));
    auto fn_conn = reinterpret_cast<ConnectionNumberFn>(::dlsym(x11, "XConnectionNumber"));
    auto fn_destroy_win = reinterpret_cast<DestroyWindowFn>(::dlsym(x11, "XDestroyWindow"));
    auto fn_xfree = reinterpret_cast<FreeFn>(::dlsym(x11, "XFree"));

    auto fn_glx_vis = reinterpret_cast<GlxChooseVisualFn>(::dlsym(libgl, "glXChooseVisual"));
    auto fn_glx_ctx = reinterpret_cast<GlxCreateContextFn>(::dlsym(libgl, "glXCreateContext"));
    auto fn_glx_mkcur = reinterpret_cast<GlxMakeCurrentFn>(::dlsym(libgl, "glXMakeCurrent"));
    auto fn_glx_dctx = reinterpret_cast<GlxDestroyContextFn>(::dlsym(libgl, "glXDestroyContext"));
    auto fn_glx_swap = reinterpret_cast<GlxSwapBuffersFn>(::dlsym(libgl, "glXSwapBuffers"));
    auto fn_glx_proc = reinterpret_cast<GlxGetProcFn>(::dlsym(libgl, "glXGetProcAddressARB"));

    if (!fn_open || !fn_close || !fn_create_win || !fn_glx_vis || !fn_glx_ctx || !fn_glx_mkcur || !fn_glx_swap) {
        ::dlclose(libgl);
        ::dlclose(x11);
        return cfire::make_error("surface.run: missing required X11/GLX runtime symbols");
    }

    detail::DisplayPtr dpy = fn_open(nullptr);
    if (!dpy) {
        ::dlclose(libgl);
        ::dlclose(x11);
        return cfire::make_error("surface.run: XOpenDisplay failed");
    }

    int screen = fn_screen(dpy);
    detail::WindowId root = fn_root(dpy, screen);
    int vis_attrs[] = {4 /*RGBA*/, 5 /*DOUBLEBUFFER*/, 12 /*DEPTH_SIZE*/, 0, 0};
    detail::XVisualInfoMin* vi = fn_glx_vis(dpy, screen, vis_attrs);
    if (!vi) {
        fn_close(dpy);
        ::dlclose(libgl);
        ::dlclose(x11);
        return cfire::make_error("surface.run: glXChooseVisual found no suitable RGBA visual");
    }

    float cur_w = static_cast<float>(width > 0 ? width : 430);
    float cur_h = static_cast<float>(height > 0 ? height : 932);
    detail::XSetWindowAttributesMin swa{};
    swa.colormap = fn_cmap(dpy, root, vi->visual, 0);
    swa.event_mask = detail::kEventMask;
    constexpr unsigned long kCWColormap = 1UL << 13;
    constexpr unsigned long kCWEventMask = 1UL << 11;

    detail::WindowId win = fn_create_win(
        dpy, root, 0, 0,
        static_cast<unsigned int>(cur_w), static_cast<unsigned int>(cur_h),
        0, vi->depth, 1 /*InputOutput*/, vi->visual, kCWColormap | kCWEventMask, &swa
    );
    detail::GLXContextPtr ctx = fn_glx_ctx(dpy, vi, nullptr, 1);
    fn_xfree(vi);

    if (!win || !ctx || !fn_glx_mkcur(dpy, win, ctx)) {
        if (ctx && fn_glx_dctx) fn_glx_dctx(dpy, ctx);
        if (win && fn_destroy_win) fn_destroy_win(dpy, win);
        fn_close(dpy);
        ::dlclose(libgl);
        ::dlclose(x11);
        return cfire::make_error("surface.run: failed to initialize GLX context");
    }

    std::string t_str(title);
    if (fn_name) fn_name(dpy, win, t_str.c_str());
    detail::AtomId wm_del = fn_atom ? fn_atom(dpy, "WM_DELETE_WINDOW", 0) : 0;
    if (wm_del && fn_wm_proto) fn_wm_proto(dpy, win, &wm_del, 1);
    if (fn_map) fn_map(dpy, win);

    cfire::gfx::gl::GlRenderer renderer{};
    if (!renderer.init(detail::load_glx_procs(libgl, fn_glx_proc))) {
        renderer.destroy();
        fn_glx_mkcur(dpy, 0, nullptr);
        if (fn_glx_dctx) fn_glx_dctx(dpy, ctx);
        if (fn_destroy_win) fn_destroy_win(dpy, win);
        fn_close(dpy);
        ::dlclose(libgl);
        ::dlclose(x11);
        return cfire::make_error("surface.run: OpenGL 3.3 Core shaders unavailable on this X11 GLX driver");
    }

    if (set_metrics_cb) set_metrics_cb(cur_w, cur_h, 1.0f, false);
    if (on_lifecycle) on_lifecycle(true);

    bool running = true;
    bool btn_down = false;
    float last_x = 0.0f, last_y = 0.0f;
    std::int64_t last_us = cfire::time::now_us();
    int xfd = fn_conn ? fn_conn(dpy) : -1;

    while (running) {
        while (fn_pending(dpy) > 0) {
            detail::XEventBuf ev{};
            fn_next_ev(dpy, &ev);
            if (ev.type == detail::kClientMessage && wm_del && static_cast<detail::AtomId>(ev.cmsg.data.l[0]) == wm_del) {
                running = false;
            } else if (ev.type == detail::kConfigureNotify) {
                cur_w = static_cast<float>(std::max(1, ev.cfg.width));
                cur_h = static_cast<float>(std::max(1, ev.cfg.height));
                if (set_metrics_cb) set_metrics_cb(cur_w, cur_h, 1.0f, false);
            } else if (ev.type == detail::kButtonPress) {
                float x = static_cast<float>(ev.ptr.x), y = static_cast<float>(ev.ptr.y);
                if (ev.ptr.detail == 4 || ev.ptr.detail == 5) {
                    float dy = (ev.ptr.detail == 4) ? 16.0f : -16.0f;
                    if (push_input_cb) push_input_cb(7, x, y, 0.0f, dy, 0);
                } else {
                    btn_down = true;
                    last_x = x; last_y = y;
                    if (push_input_cb) push_input_cb(1, x, y, 0.0f, 0.0f, 0);
                }
            } else if (ev.type == detail::kMotionNotify && btn_down) {
                float x = static_cast<float>(ev.ptr.x), y = static_cast<float>(ev.ptr.y);
                if (push_input_cb) push_input_cb(2, x, y, x - last_x, y - last_y, 0);
                last_x = x; last_y = y;
            } else if (ev.type == detail::kButtonRelease && btn_down) {
                btn_down = false;
                if (push_input_cb) push_input_cb(3, static_cast<float>(ev.ptr.x), static_cast<float>(ev.ptr.y), 0.0f, 0.0f, 0);
            } else if (ev.type == detail::kKeyPress) {
                if (push_input_cb) push_input_cb(5, 0.0f, 0.0f, 0.0f, 0.0f, static_cast<std::int32_t>(ev.ptr.detail));
            } else if (ev.type == detail::kKeyRelease) {
                if (push_input_cb) push_input_cb(6, 0.0f, 0.0f, 0.0f, 0.0f, static_cast<std::int32_t>(ev.ptr.detail));
            }
        }
        if (!running) break;

        std::int64_t now_us = cfire::time::now_us();
        float dt = std::clamp(static_cast<float>(now_us - last_us) / 1000000.0f, 1.0f / 240.0f, 0.1f);
        last_us = now_us;

        if (on_frame) on_frame(dt);
        pull_frame([&](cfire::gfx::Color clear_col, float time_sec, std::span<const cfire::gfx::DrawCmd> cmds) {
            sync_atlas(renderer);
            renderer.render_frame(cur_w, cur_h, 1.0f, time_sec, clear_col, cmds, lookup_tex, lookup_custom);
        });
        fn_glx_swap(dpy, win);

        int fps = desired_fps_fn();
        if (xfd >= 0 && fn_pending(dpy) == 0) {
            fd_set fds;
            FD_ZERO(&fds);
            FD_SET(xfd, &fds);
            if (fps <= 0) {
                (void)::select(xfd + 1, &fds, nullptr, nullptr, nullptr);
            } else {
                struct timeval tv{};
                long us = std::max(4000L, 1000000L / static_cast<long>(std::min(fps, 120)));
                tv.tv_sec = 0;
                tv.tv_usec = us;
                (void)::select(xfd + 1, &fds, nullptr, nullptr, &tv);
            }
        }
    }

    if (on_lifecycle) on_lifecycle(false);
    renderer.destroy();
    fn_glx_mkcur(dpy, 0, nullptr);
    if (fn_glx_dctx) fn_glx_dctx(dpy, ctx);
    if (fn_destroy_win) fn_destroy_win(dpy, win);
    fn_close(dpy);
    ::dlclose(libgl);
    ::dlclose(x11);
    return {};
}

} // namespace cfire::gfx::xlinux
#endif
