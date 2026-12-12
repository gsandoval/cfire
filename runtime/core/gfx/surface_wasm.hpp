#pragma once

#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
#include "surface_gl_common.hpp"
#include "../time.hpp"

#include <emscripten.h>
#include <emscripten/html5.h>
#include <GLES3/gl3.h>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <functional>
#include <span>
#include <string_view>

namespace cfire::gfx::wasm {

namespace detail {

struct WasmHost {
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE ctx = 0;
    cfire::gfx::gl::GlRenderer renderer{};
    float width_pt = 430.0f;
    float height_pt = 932.0f;
    float scale = 1.0f;
    bool down = false;
    float last_x = 0.0f;
    float last_y = 0.0f;
    std::int64_t last_us = 0;

    void (*push_input)(std::int32_t, float, float, float, float, std::int32_t) = nullptr;
    void (*set_metrics)(float, float, float, bool) = nullptr;
    std::function<void(float)> on_frame{};
    std::function<void()> render_hook{};
    int (*desired_fps)() = nullptr;
};

inline auto host() noexcept -> WasmHost& {
    static WasmHost h{};
    return h;
}

inline void update_canvas_size() noexcept {
    auto& h = host();
    double css_w = 0.0, css_h = 0.0;
    emscripten_get_element_css_size("#canvas", &css_w, &css_h);
    double dpr = emscripten_get_device_pixel_ratio();
    if (css_w <= 1.0) css_w = 430.0;
    if (css_h <= 1.0) css_h = 932.0;
    if (dpr < 1.0) dpr = 1.0;
    int px_w = std::max(1, static_cast<int>(css_w * dpr + 0.5));
    int px_h = std::max(1, static_cast<int>(css_h * dpr + 0.5));
    int cur_pw = 0, cur_ph = 0;
    emscripten_get_canvas_element_size("#canvas", &cur_pw, &cur_ph);
    if (cur_pw != px_w || cur_ph != px_h) {
        emscripten_set_canvas_element_size("#canvas", px_w, px_h);
    }
    h.width_pt = static_cast<float>(css_w);
    h.height_pt = static_cast<float>(css_h);
    h.scale = static_cast<float>(dpr);
    if (h.set_metrics) h.set_metrics(h.width_pt, h.height_pt, h.scale, false);
}

inline EM_BOOL on_mouse_cb(int type, const EmscriptenMouseEvent* ev, void*) {
    auto& h = host();
    float x = static_cast<float>(ev->targetX);
    float y = static_cast<float>(ev->targetY);
    if (type == EMSCRIPTEN_EVENT_MOUSEDOWN) {
        h.down = true;
        h.last_x = x; h.last_y = y;
        if (h.push_input) h.push_input(1, x, y, 0.0f, 0.0f, 0);
    } else if (type == EMSCRIPTEN_EVENT_MOUSEMOVE && h.down) {
        if (h.push_input) h.push_input(2, x, y, x - h.last_x, y - h.last_y, 0);
        h.last_x = x; h.last_y = y;
    } else if (type == EMSCRIPTEN_EVENT_MOUSEUP && h.down) {
        h.down = false;
        if (h.push_input) h.push_input(3, x, y, 0.0f, 0.0f, 0);
    }
    return EM_TRUE;
}

inline EM_BOOL on_wheel_cb(int, const EmscriptenWheelEvent* ev, void*) {
    auto& h = host();
    if (h.push_input) {
        h.push_input(7, static_cast<float>(ev->mouse.targetX), static_cast<float>(ev->mouse.targetY),
                     static_cast<float>(-ev->deltaX), static_cast<float>(-ev->deltaY), 0);
    }
    return EM_TRUE;
}

inline EM_BOOL on_key_cb(int type, const EmscriptenKeyboardEvent* ev, void*) {
    auto& h = host();
    std::int32_t kind = (type == EMSCRIPTEN_EVENT_KEYDOWN) ? 5 : 6;
    std::int32_t code = static_cast<std::int32_t>(ev->key[0]);
    if (h.push_input) h.push_input(kind, 0.0f, 0.0f, 0.0f, 0.0f, code);
    return EM_FALSE;
}

inline void main_loop_tick() {
    auto& h = host();
    if (h.desired_fps && h.desired_fps() <= 0) {
        return; // Adaptive idle: skip GPU draw cleanly
    }
    update_canvas_size();
    std::int64_t now_us = cfire::time::now_us();
    float dt = std::clamp(static_cast<float>(now_us - h.last_us) / 1000000.0f, 1.0f / 240.0f, 0.1f);
    h.last_us = now_us;
    if (h.on_frame) h.on_frame(dt);
    if (h.render_hook) h.render_hook();
}

} // namespace detail

[[nodiscard]] inline auto is_supported() noexcept -> bool {
    const char* hl = std::getenv("CFIRE_HEADLESS_TEST");
    if (hl != nullptr && std::string_view(hl) == "1") return false;
    int ok = EM_ASM_INT({
        if (typeof document === 'undefined') return 0;
        var c = document.getElementById('canvas');
        if (!c || !c.getContext) return 0;
        return c.getContext('webgl2') ? 1 : 0;
    });
    return ok != 0;
}

template <typename RenderHookFn>
[[nodiscard]] inline auto run_window(
    std::string_view title,
    std::int32_t width,
    std::int32_t height,
    void (*push_input_cb)(std::int32_t, float, float, float, float, std::int32_t),
    void (*set_metrics_cb)(float, float, float, bool),
    std::function<void(float)> on_frame,
    std::function<void(bool)> on_lifecycle,
    RenderHookFn&& render_hook,
    int (*desired_fps_fn)()
) -> std::expected<void, cfire::Error> {
    (void)title; (void)width; (void)height;
    EmscriptenWebGLContextAttributes attrs{};
    emscripten_webgl_init_context_attributes(&attrs);
    attrs.majorVersion = 2;
    attrs.minorVersion = 0;
    attrs.alpha = EM_FALSE;
    attrs.antialias = EM_FALSE;

    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE ctx = emscripten_webgl_create_context("#canvas", &attrs);
    if (ctx <= 0 || emscripten_webgl_make_context_current(ctx) != EMSCRIPTEN_RESULT_SUCCESS) {
        return cfire::make_error("surface.run: failed to initialize WebGL2 context on #canvas");
    }

    auto& h = detail::host();
    h.ctx = ctx;
    if (!h.renderer.init(cfire::gfx::gl::load_emscripten_gl_procs())) {
        return cfire::make_error("surface.run: failed to compile WebGL2 GLSL ES 300 shaders");
    }
    h.push_input = push_input_cb;
    h.set_metrics = set_metrics_cb;
    h.on_frame = std::move(on_frame);
    h.render_hook = std::function<void()>(std::forward<RenderHookFn>(render_hook));
    h.desired_fps = desired_fps_fn;
    h.last_us = cfire::time::now_us();

    detail::update_canvas_size();
    emscripten_set_mousedown_callback("#canvas", nullptr, EM_TRUE, detail::on_mouse_cb);
    emscripten_set_mousemove_callback("#canvas", nullptr, EM_TRUE, detail::on_mouse_cb);
    emscripten_set_mouseup_callback("#canvas", nullptr, EM_TRUE, detail::on_mouse_cb);
    emscripten_set_wheel_callback("#canvas", nullptr, EM_TRUE, detail::on_wheel_cb);
    emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_TRUE, detail::on_key_cb);
    emscripten_set_keyup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_TRUE, detail::on_key_cb);

    if (on_lifecycle) on_lifecycle(true);
    emscripten_set_main_loop(detail::main_loop_tick, 0, EM_TRUE);
    return {};
}

} // namespace cfire::gfx::wasm
#endif
