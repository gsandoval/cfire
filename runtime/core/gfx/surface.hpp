#pragma once

#include "draw_cmd.hpp"
#include "font_atlas.hpp"
#include "icons.hpp"
#include "raster.hpp"
#include "sdf_cpu.hpp"
#include "../os.hpp"
#include "../time.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <expected>
#include <filesystem>
#include <functional>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
extern "C" {
    using CfireSurfFrameCb = void (*)(float dt_sec);
    using CfireSurfLifecycleCb = void (*)(std::int32_t active);
    using CfireSurfInputCb = void (*)(std::int32_t kind, float x, float y, float dx, float dy, std::int32_t key_code, std::int64_t ts_us);
    using CfireSurfMetricsCb = void (*)(float w_pt, float h_pt, float scale, float top, float bottom, float left, float right, std::int32_t dark, std::int32_t low_power);
    using CfireSurfGetFrameCb = void (*)(const void** out_cmds, std::int32_t* out_count, float* cr, float* cg, float* cb, float* ca, float* out_time_sec);
    using CfireSurfSyncAtlasCb = void (*)(const void** out_ptr, std::int32_t* out_sz, std::int32_t* out_dirty, std::int32_t* out_realloc, std::int32_t* x0, std::int32_t* y0, std::int32_t* x1, std::int32_t* y1);
    using CfireSurfGetTexCb = void (*)(std::int32_t slot, const void** out_ptr, std::int32_t* out_w, std::int32_t* out_h);

    void cfire_apple_surface_set_callbacks(
        CfireSurfFrameCb on_frame,
        CfireSurfLifecycleCb on_lifecycle,
        CfireSurfInputCb on_input,
        CfireSurfMetricsCb on_metrics,
        CfireSurfGetFrameCb on_get_frame,
        CfireSurfSyncAtlasCb on_sync_atlas,
        CfireSurfGetTexCb on_get_tex
    );
    void cfire_apple_surface_set_cache_dir(const char* dir_ptr);
    std::int32_t cfire_apple_surface_is_supported(void);
    std::int32_t cfire_apple_surface_is_low_power_mode(void);
    void cfire_apple_surface_wake(std::int32_t mode, std::int32_t active_frames, std::int32_t ambient_fps, std::int32_t force_redraw);
    void cfire_apple_surface_upload_texture(std::int32_t slot, const void* ptr, std::int32_t w, std::int32_t h);
    void cfire_apple_surface_free_texture(std::int32_t slot);
    std::int32_t cfire_apple_surface_register_custom_effect(std::uint32_t eff_id, const char* metal_fn_src);
    std::int32_t cfire_apple_surface_render_offscreen(std::int32_t w_px, std::int32_t h_px, float scale, std::uint8_t* out_rgba);
    std::int32_t cfire_apple_surface_run(const char* title_ptr, std::int32_t w, std::int32_t h);
}
#elif defined(_WIN32)
#include "surface_win32.hpp"
#elif defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
#include "surface_wasm.hpp"
#elif defined(__linux__)
#include "surface_linux.hpp"
#endif

namespace cfire::surface {

using Color = cfire::gfx::Color;
using Align = cfire::gfx::Align;
using Icon = cfire::gfx::Icon;
using TextMetrics = cfire::gfx::TextMetrics;
using Image = cfire::raster::Image;

using cfire::gfx::from_hex;
using cfire::gfx::rgb;
using cfire::gfx::rgba;

struct Rect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

[[nodiscard]] constexpr inline auto rect(float x, float y, float w, float h) noexcept -> Rect {
    return Rect{x, y, w, h};
}

[[nodiscard]] constexpr inline auto hit_test(const Rect& rc, float px, float py) noexcept -> bool {
    return px >= rc.x && px <= (rc.x + rc.w) && py >= rc.y && py <= (rc.y + rc.h);
}

[[nodiscard]] constexpr inline auto inset(const Rect& rc, float dx, float dy) noexcept -> Rect {
    return Rect{
        rc.x + dx,
        rc.y + dy,
        std::max(0.0f, rc.w - dx * 2.0f),
        std::max(0.0f, rc.h - dy * 2.0f)
    };
}

enum class FrameMode : std::int32_t {
    Adaptive = 0,
    OnDemand = 1,
    Continuous = 2
};

enum class TouchKind : std::int32_t {
    None = 0,
    Down = 1,
    Move = 2,
    Up = 3,
    Cancel = 4,
    KeyDown = 5,
    KeyUp = 6,
    Scroll = 7
};

using FontRole = cfire::gfx::FontRole;

struct CustomEvalCtx {
    float local_x = 0.0f;
    float local_y = 0.0f;
    float size_w = 0.0f;
    float size_h = 0.0f;
    Color fill{};
    Color border{};
    float p0_x = 0.0f;
    float p0_y = 0.0f;
    float p0_z = 0.0f;
    float p0_w = 0.0f;
    float p1_x = 0.0f;
    float p1_y = 0.0f;
    float time_sec = 0.0f;
    float aa = 1.0f;
};

struct InputEvent {
    TouchKind kind = TouchKind::None;
    float x = 0.0f;
    float y = 0.0f;
    float dx = 0.0f;
    float dy = 0.0f;
    std::int32_t key_code = 0;
    std::int64_t timestamp_us = 0;
};

struct Metrics {
    float width_pt = 430.0f;
    float height_pt = 932.0f;
    float scale = 2.0f;
    float safe_top = 0.0f;
    float safe_bottom = 0.0f;
    float safe_left = 0.0f;
    float safe_right = 0.0f;
    bool dark_mode = false;
    bool low_power_mode = false;
};

inline void request_active_frames(std::int32_t frames = 2) noexcept;

struct Spring {
    float val = 0.0f;
    float vel = 0.0f;
    float stiffness = 240.0f;
    float damping = 22.0f;

    [[nodiscard]] auto step(float dt, float target) noexcept -> float {
        float safe_dt = std::clamp(dt, 0.001f, 0.033f);
        float force = (target - val) * stiffness - vel * damping;
        vel += force * safe_dt;
        val += vel * safe_dt;
        if (!is_settled(target, 0.005f)) {
            request_active_frames(2);
        } else {
            val = target;
            vel = 0.0f;
        }
        return val;
    }

    [[nodiscard]] auto is_settled(float target, float eps = 0.01f) const noexcept -> bool {
        return std::abs(target - val) <= eps && std::abs(vel) <= eps * 5.0f;
    }
};

[[nodiscard]] constexpr inline auto make_spring(float initial, float stiffness = 240.0f, float damping = 22.0f) noexcept -> Spring {
    return Spring{initial, 0.0f, stiffness, damping};
}

struct MomentumScroll {
    float offset_y = 0.0f;
    float vel_y = 0.0f;
    float max_scroll = 0.0f;
    bool dragging = false;

    void begin_drag() noexcept {
        dragging = true;
        vel_y = 0.0f;
        request_active_frames(2);
    }

    void drag(float dy, float dt) noexcept {
        offset_y = std::clamp(offset_y - dy, 0.0f, std::max(0.0f, max_scroll));
        float safe_dt = std::clamp(dt, 0.004f, 0.05f);
        vel_y = (-dy) / safe_dt;
        request_active_frames(2);
    }

    void end_drag() noexcept {
        dragging = false;
        request_active_frames(2);
    }

    [[nodiscard]] auto step(float dt) noexcept -> float {
        float max_s = std::max(0.0f, max_scroll);
        if (!dragging) {
            float safe_dt = std::clamp(dt, 0.001f, 0.033f);
            offset_y += vel_y * safe_dt;
            vel_y *= std::pow(0.88f, safe_dt * 60.0f);
            if (offset_y < 0.0f) {
                offset_y = 0.0f;
                vel_y = 0.0f;
            }
            if (offset_y > max_s) {
                offset_y = max_s;
                vel_y = 0.0f;
            }
            if (std::abs(vel_y) < 1.0f) {
                vel_y = 0.0f;
            } else {
                request_active_frames(2);
            }
        }
        return offset_y;
    }

    [[nodiscard]] auto is_moving() const noexcept -> bool {
        return dragging || std::abs(vel_y) >= 1.0f;
    }
};

[[nodiscard]] constexpr inline auto make_scroll(float max_scroll) noexcept -> MomentumScroll {
    return MomentumScroll{0.0f, 0.0f, std::max(0.0f, max_scroll), false};
}

namespace detail {

struct TextureSlotData {
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::vector<std::uint8_t> pixels{};
};

struct CustomEffectDef {
    std::string name{};
    std::string metal_src{};
    std::string glsl_src{};
};

struct SurfaceState {
    std::mutex mtx{};
    std::vector<cfire::gfx::DrawCmd> cmds{};
    std::vector<std::array<float, 4>> clip_stack{};
    cfire::gfx::FontAtlas atlas{};
    std::unordered_map<std::int32_t, TextureSlotData> textures{};
    std::vector<std::int32_t> freed_tex_slots{};
    std::int32_t next_tex_slot = 1;
    std::unordered_map<std::int32_t, CustomEffectDef> custom_effects{};
    std::unordered_map<std::int32_t, cfire::gfx::CustomCpuEvalFn> custom_cpu_fallbacks{};
    std::int32_t next_custom_id = 1;

    std::deque<InputEvent> input_queue{};
    Metrics metrics{};
    Color clear_color{0.0f, 0.0f, 0.0f, 1.0f};
    float elapsed_sec = 0.0f;
    FrameMode frame_mode = FrameMode::Adaptive;
    std::int32_t ambient_fps = 0;
    std::int32_t active_frames = 4;

    std::function<void(float)> on_frame{};
    std::function<void(bool)> on_lifecycle{};
    bool callbacks_registered = false;
};

inline auto state() -> SurfaceState& {
    static SurfaceState st{};
    return st;
}

inline auto active_clip_locked(const SurfaceState& st) noexcept -> std::array<float, 4> {
    return st.clip_stack.empty() ? cfire::gfx::kUnclippedBounds : st.clip_stack.back();
}

inline void push_cmd_locked(SurfaceState& st, const cfire::gfx::DrawCmd& cmd) {
    if (cfire::gfx::clip_intersects(cmd)) {
        st.cmds.push_back(cmd);
    }
}

#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
inline void apple_on_frame_cb(float dt) {
    std::function<void(float)> cb;
    {
        std::lock_guard<std::mutex> lk(state().mtx);
        state().elapsed_sec += std::clamp(dt, 0.0f, 0.25f);
        cb = state().on_frame;
    }
    if (cb) cb(dt);
}

inline void apple_on_lifecycle_cb(std::int32_t active) {
    std::function<void(bool)> cb;
    {
        std::lock_guard<std::mutex> lk(state().mtx);
        cb = state().on_lifecycle;
    }
    if (cb) cb(active != 0);
}

inline void apple_on_input_cb(
    std::int32_t kind, float x, float y, float dx, float dy, std::int32_t key_code, std::int64_t ts_us
) {
    std::lock_guard<std::mutex> lk(state().mtx);
    if (state().input_queue.size() < 256) {
        state().input_queue.push_back(InputEvent{
            static_cast<TouchKind>(kind), x, y, dx, dy, key_code, ts_us
        });
    }
}

inline void apple_on_metrics_cb(
    float w_pt, float h_pt, float scale, float top, float bottom, float left, float right,
    std::int32_t dark, std::int32_t low_power
) {
    std::lock_guard<std::mutex> lk(state().mtx);
    state().metrics = Metrics{
        w_pt, h_pt, scale, top, bottom, left, right,
        dark != 0, low_power != 0
    };
}

inline void apple_on_get_frame_cb(
    const void** out_cmds, std::int32_t* out_count,
    float* cr, float* cg, float* cb, float* ca, float* out_time_sec
) {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    if (out_cmds) *out_cmds = st.cmds.empty() ? nullptr : st.cmds.data();
    if (out_count) *out_count = static_cast<std::int32_t>(st.cmds.size());
    if (cr) *cr = st.clear_color.r;
    if (cg) *cg = st.clear_color.g;
    if (cb) *cb = st.clear_color.b;
    if (ca) *ca = st.clear_color.a;
    if (out_time_sec) *out_time_sec = st.elapsed_sec;
}

inline void apple_on_sync_atlas_cb(
    const void** out_ptr, std::int32_t* out_sz,
    std::int32_t* out_dirty, std::int32_t* out_realloc,
    std::int32_t* x0, std::int32_t* y0, std::int32_t* x1, std::int32_t* y1
) {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    st.atlas.ensure_default_slot();
    if (out_ptr) *out_ptr = st.atlas.pixels.empty() ? nullptr : st.atlas.pixels.data();
    if (out_sz) *out_sz = st.atlas.atlas_size;
    if (out_dirty) *out_dirty = st.atlas.dirty ? 1 : 0;
    if (out_realloc) *out_realloc = st.atlas.reallocated ? 1 : 0;
    if (x0) *x0 = st.atlas.dirty_x0;
    if (y0) *y0 = st.atlas.dirty_y0;
    if (x1) *x1 = st.atlas.dirty_x1;
    if (y1) *y1 = st.atlas.dirty_y1;
    st.atlas.clear_dirty();
}

inline void apple_on_get_tex_cb(
    std::int32_t slot, const void** out_ptr, std::int32_t* out_w, std::int32_t* out_h
) {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    auto it = st.textures.find(slot);
    if (it == st.textures.end() || it->second.pixels.empty()) {
        if (out_ptr) *out_ptr = nullptr;
        if (out_w) *out_w = 0;
        if (out_h) *out_h = 0;
        return;
    }
    if (out_ptr) *out_ptr = it->second.pixels.data();
    if (out_w) *out_w = it->second.width;
    if (out_h) *out_h = it->second.height;
}

inline void ensure_apple_bridge_ready() {
    auto& st = state();
    bool need_reg = false;
    {
        std::lock_guard<std::mutex> lk(st.mtx);
        if (!st.callbacks_registered) {
            st.callbacks_registered = true;
            need_reg = true;
        }
    }
    if (need_reg) {
        if (auto cdir = cfire::os::cache_dir("cfire_shaders")) {
            cfire_apple_surface_set_cache_dir(cdir->c_str());
        }
        cfire_apple_surface_set_callbacks(
            &apple_on_frame_cb,
            &apple_on_lifecycle_cb,
            &apple_on_input_cb,
            &apple_on_metrics_cb,
            &apple_on_get_frame_cb,
            &apple_on_sync_atlas_cb,
            &apple_on_get_tex_cb
        );
    }
}
#elif defined(_WIN32) || defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB) || defined(__linux__)
inline void gl_on_frame_cb(float dt) {
    std::function<void(float)> cb;
    {
        std::lock_guard<std::mutex> lk(state().mtx);
        state().elapsed_sec += std::clamp(dt, 0.0f, 0.25f);
        if (state().active_frames > 0) --state().active_frames;
        cb = state().on_frame;
    }
    if (cb) cb(dt);
}

inline void gl_on_lifecycle_cb(bool active) {
    std::function<void(bool)> cb;
    {
        std::lock_guard<std::mutex> lk(state().mtx);
        if (active) state().active_frames = std::max<std::int32_t>(state().active_frames, 3);
        cb = state().on_lifecycle;
    }
    if (cb) cb(active);
}

inline void gl_push_input_cb(
    std::int32_t kind, float x, float y, float dx, float dy, std::int32_t key_code
) {
    std::int64_t ts = cfire::time::now_us();
    std::lock_guard<std::mutex> lk(state().mtx);
    if (state().input_queue.size() < 256) {
        state().input_queue.push_back(InputEvent{
            static_cast<TouchKind>(kind), x, y, dx, dy, key_code, ts
        });
    }
    state().active_frames = std::max<std::int32_t>(state().active_frames, 2);
}

inline void gl_set_metrics_cb(float w_pt, float h_pt, float scale, bool low_power) {
    std::lock_guard<std::mutex> lk(state().mtx);
    state().metrics.width_pt = w_pt;
    state().metrics.height_pt = h_pt;
    state().metrics.scale = scale;
    state().metrics.low_power_mode = low_power;
    state().active_frames = std::max<std::int32_t>(state().active_frames, 2);
}

inline auto gl_desired_fps() noexcept -> int {
    std::lock_guard<std::mutex> lk(state().mtx);
    if (state().frame_mode == FrameMode::Continuous) return state().metrics.low_power_mode ? 60 : 120;
    if (state().active_frames > 0) return state().metrics.low_power_mode ? 60 : 120;
    if (state().ambient_fps > 0) {
        return state().metrics.low_power_mode ? std::min<int>(state().ambient_fps, 30) : static_cast<int>(state().ambient_fps);
    }
    return 0;
}

template <typename Fn>
inline void gl_pull_frame(Fn&& fn) {
    Color clear_col{};
    float time_sec = 0.0f;
    std::vector<cfire::gfx::DrawCmd> cmds_copy;
    {
        auto& st = state();
        std::lock_guard<std::mutex> lk(st.mtx);
        clear_col = st.clear_color;
        time_sec = st.elapsed_sec;
        cmds_copy = st.cmds;
    }
    fn(clear_col, time_sec, std::span<const cfire::gfx::DrawCmd>(cmds_copy));
}

inline void gl_sync_atlas(cfire::gfx::gl::GlRenderer& renderer) {
    std::vector<std::int32_t> freed;
    {
        auto& st = state();
        std::lock_guard<std::mutex> lk(st.mtx);
        renderer.sync_atlas(st.atlas);
        if (!st.freed_tex_slots.empty()) {
            freed.swap(st.freed_tex_slots);
        }
    }
    for (std::int32_t s : freed) {
        renderer.free_texture(s);
    }
}

inline auto gl_lookup_tex(cfire::gfx::gl::GlRenderer& renderer, std::int32_t slot) -> unsigned int {
    if (auto it = renderer.textures.find(slot); it != renderer.textures.end() && it->second.id != 0) {
        return it->second.id;
    }
    std::int32_t w = 0, h = 0;
    std::vector<std::uint8_t> px;
    {
        auto& st = state();
        std::lock_guard<std::mutex> lk(st.mtx);
        auto it = st.textures.find(slot);
        if (it == st.textures.end() || it->second.pixels.empty()) return renderer.fallback_tex;
        w = it->second.width;
        h = it->second.height;
        px = it->second.pixels;
    }
    return renderer.ensure_texture(slot, w, h, px.data());
}

inline auto gl_lookup_custom(std::uint32_t eff_id) -> std::string {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    auto it = st.custom_effects.find(static_cast<std::int32_t>(eff_id));
    if (it == st.custom_effects.end()) return {};
    return it->second.glsl_src;
}
#endif

} // namespace detail

// ============================================================================
// Capabilities, Pacing & Metrics
// ============================================================================

[[nodiscard]] inline auto is_windowed_supported() noexcept -> bool {
    const char* hl = std::getenv("CFIRE_HEADLESS_TEST");
    if (hl != nullptr && std::string_view(hl) == "1") return false;
#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
    return cfire_apple_surface_is_supported() != 0;
#elif defined(_WIN32)
    return cfire::gfx::win32::is_supported();
#elif defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    return cfire::gfx::wasm::is_supported();
#elif defined(__linux__)
    return cfire::gfx::xlinux::is_supported();
#else
    return false;
#endif
}

[[nodiscard]] inline auto is_low_power_mode() noexcept -> bool {
#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
    return cfire_apple_surface_is_low_power_mode() != 0;
#elif defined(_WIN32)
    return cfire::gfx::win32::is_low_power();
#else
    return false;
#endif
}

inline void set_frame_mode(FrameMode mode) noexcept {
    std::int32_t act = 0, amb = 0;
    {
        auto& st = detail::state();
        std::lock_guard<std::mutex> lk(st.mtx);
        st.frame_mode = mode;
        st.active_frames = std::max<std::int32_t>(st.active_frames, 2);
        act = st.active_frames;
        amb = st.ambient_fps;
    }
#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
    cfire_apple_surface_wake(static_cast<std::int32_t>(mode), act, amb, 1);
#elif defined(_WIN32)
    (void)act; (void)amb;
    cfire::gfx::win32::wake_loop();
#else
    (void)act; (void)amb;
#endif
}

inline void request_redraw() noexcept {
    std::int32_t m = 0, act = 1, amb = 0;
    {
        auto& st = detail::state();
        std::lock_guard<std::mutex> lk(st.mtx);
        m = static_cast<std::int32_t>(st.frame_mode);
        st.active_frames = std::max<std::int32_t>(st.active_frames, 1);
        act = st.active_frames;
        amb = st.ambient_fps;
    }
#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
    cfire_apple_surface_wake(m, act, amb, 1);
#elif defined(_WIN32)
    (void)m; (void)act; (void)amb;
    cfire::gfx::win32::wake_loop();
#else
    (void)m; (void)act; (void)amb;
#endif
}

inline void request_active_frames(std::int32_t frames) noexcept {
    std::int32_t clamped = std::clamp<std::int32_t>(frames, 1, 240);
    std::int32_t m = 0, act = clamped, amb = 0;
    {
        auto& st = detail::state();
        std::lock_guard<std::mutex> lk(st.mtx);
        st.active_frames = std::max(st.active_frames, clamped);
        m = static_cast<std::int32_t>(st.frame_mode);
        act = st.active_frames;
        amb = st.ambient_fps;
    }
#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
    cfire_apple_surface_wake(m, act, amb, 1);
#elif defined(_WIN32)
    (void)m; (void)act; (void)amb;
    cfire::gfx::win32::wake_loop();
#else
    (void)m; (void)act; (void)amb;
#endif
}

inline void request_ambient_fps(std::int32_t fps = 30) noexcept {
    std::int32_t clamped = std::clamp<std::int32_t>(fps, 0, 120);
    std::int32_t m = 0, act = 0;
    {
        auto& st = detail::state();
        std::lock_guard<std::mutex> lk(st.mtx);
        st.ambient_fps = clamped;
        m = static_cast<std::int32_t>(st.frame_mode);
        act = st.active_frames;
    }
#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
    cfire_apple_surface_wake(m, act, clamped, 0);
#elif defined(_WIN32)
    (void)m; (void)act;
    cfire::gfx::win32::wake_loop();
#else
    (void)m; (void)act;
#endif
}

[[nodiscard]] inline auto metrics() noexcept -> Metrics {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    return st.metrics;
}

[[nodiscard]] inline auto pop_input() noexcept -> InputEvent {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    if (st.input_queue.empty()) return InputEvent{};
    InputEvent ev = st.input_queue.front();
    st.input_queue.pop_front();
    return ev;
}

inline void inject_touch(
    TouchKind kind,
    float x, float y,
    float dx = 0.0f, float dy = 0.0f,
    std::int32_t key_code = 0
) noexcept {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    if (st.input_queue.size() < 256) {
        st.input_queue.push_back(InputEvent{
            kind, x, y, dx, dy, key_code, cfire::time::now_us()
        });
    }
}

// ============================================================================
// Frame Recording & Immediate-Mode Drawing Commands
// ============================================================================

inline void begin_frame(Color clear_color = Color{0.0f, 0.0f, 0.0f, 1.0f}) {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    st.cmds.clear();
    st.clip_stack.clear();
    st.clear_color = clear_color;
}

inline void push_clip(const Rect& rc) {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    auto next = cfire::gfx::make_clip(rc.x, rc.y, rc.w, rc.h);
    if (!st.clip_stack.empty()) {
        const auto& prev = st.clip_stack.back();
        next[0] = std::max(next[0], prev[0]);
        next[1] = std::max(next[1], prev[1]);
        next[2] = std::min(next[2], prev[2]);
        next[3] = std::min(next[3], prev[3]);
    }
    st.clip_stack.push_back(next);
}

inline void pop_clip() {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    if (!st.clip_stack.empty()) {
        st.clip_stack.pop_back();
    }
}

inline void push_rect(const Rect& rc, float radius, float border_w, Color fill, Color border) {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    detail::push_cmd_locked(st, cfire::gfx::make_rect_cmd(
        rc.x, rc.y, rc.w, rc.h, radius, radius, radius, radius,
        border_w, fill, border, 0u, 0.0f, detail::active_clip_locked(st)
    ));
}

inline void push_rounded_rect(
    const Rect& rc, float r_tl, float r_tr, float r_br, float r_bl,
    float border_w, Color fill, Color border
) {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    detail::push_cmd_locked(st, cfire::gfx::make_rect_cmd(
        rc.x, rc.y, rc.w, rc.h, r_tl, r_tr, r_br, r_bl,
        border_w, fill, border, 0u, 0.0f, detail::active_clip_locked(st)
    ));
}

inline void push_dashed_rect(const Rect& rc, float radius, float border_w, float dash_len, Color fill, Color border) {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    detail::push_cmd_locked(st, cfire::gfx::make_rect_cmd(
        rc.x, rc.y, rc.w, rc.h, radius, radius, radius, radius,
        border_w, fill, border, cfire::gfx::CMD_FLAG_DASHED, dash_len, detail::active_clip_locked(st)
    ));
}

inline void push_glow_rect(const Rect& rc, float radius, float spread, Color col) {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    detail::push_cmd_locked(st, cfire::gfx::make_rect_cmd(
        rc.x, rc.y, rc.w, rc.h, radius, radius, radius, radius,
        0.0f, col, Color{0, 0, 0, 0}, cfire::gfx::CMD_FLAG_GLOW, spread, detail::active_clip_locked(st)
    ));
}

inline void push_circle(float cx, float cy, float radius, float border_w, Color fill, Color border) {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    detail::push_cmd_locked(st, cfire::gfx::make_circle_cmd(
        cx, cy, radius, border_w, fill, border, 0u, 0.0f, 0.0f, detail::active_clip_locked(st)
    ));
}

inline void push_dashed_circle(
    float cx, float cy, float radius, float border_w, float dash_count, float rot_rad, Color fill, Color border
) {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    detail::push_cmd_locked(st, cfire::gfx::make_circle_cmd(
        cx, cy, radius, border_w, fill, border, cfire::gfx::CMD_FLAG_DASHED, dash_count, rot_rad, detail::active_clip_locked(st)
    ));
}

inline void push_line(float x1, float y1, float x2, float y2, float thickness, Color col, bool dashed = false) {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    detail::push_cmd_locked(st, cfire::gfx::make_line_cmd(
        x1, y1, x2, y2, thickness, col,
        dashed ? cfire::gfx::CMD_FLAG_DASHED : 0u, 0.0f, detail::active_clip_locked(st)
    ));
}

inline void push_glow_line(
    float x1, float y1, float x2, float y2,
    float core_w, float bloom_r, std::int32_t cadence, bool casing, Color col
) {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    std::uint32_t flags = cfire::gfx::CMD_FLAG_GLOW;
    if (casing) flags |= cfire::gfx::CMD_FLAG_CASING;
    const std::uint32_t cad = static_cast<std::uint32_t>(std::clamp<std::int32_t>(cadence, 0, 15));
    flags |= (cad << cfire::gfx::CMD_CADENCE_SHIFT);
    detail::push_cmd_locked(st, cfire::gfx::make_line_cmd(
        x1, y1, x2, y2, core_w, col, flags, bloom_r, detail::active_clip_locked(st)
    ));
}

inline void push_tri(float x0, float y0, float x1, float y1, float x2, float y2, Color col) {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    detail::push_cmd_locked(st, cfire::gfx::make_tri_cmd(
        x0, y0, x1, y1, x2, y2, col, detail::active_clip_locked(st)
    ));
}

inline void push_arc(
    float x0, float y0, float cx, float cy, float x1, float y1,
    float thickness, Color col, bool dashed = false, bool arrowhead = false
) {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    const auto clip = detail::active_clip_locked(st);
    detail::push_cmd_locked(st, cfire::gfx::make_quad_bezier_cmd(
        x0, y0, cx, cy, x1, y1, thickness, col, dashed, 0.0f, clip
    ));
    if (arrowhead) {
        cfire::gfx::emit_arrowhead(st.cmds, x1, y1, x1 - cx, y1 - cy, std::max(7.0f, thickness * 3.5f), thickness, col, clip);
    }
}

inline void push_icon(float cx, float cy, float size_pt, Icon icon, float thickness, Color col) {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    cfire::gfx::emit_icon(st.cmds, cx, cy, size_pt, icon, thickness, col, detail::active_clip_locked(st));
}

inline void push_grid(const Rect& rc, float step_pt, float thickness, Color col) {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    cfire::gfx::emit_grid_lines(st.cmds, rc.x, rc.y, rc.w, rc.h, step_pt, thickness, col, detail::active_clip_locked(st));
}

inline void push_hatch_rect(
    const Rect& rc, float radius, float border_w, float spacing_pt,
    Color fill, Color hatch, Color border
) {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    const auto clip = detail::active_clip_locked(st);
    detail::push_cmd_locked(st, cfire::gfx::make_rect_cmd(
        rc.x, rc.y, rc.w, rc.h, radius, radius, radius, radius, 0.0f, fill, Color{0,0,0,0}, 0u, 0.0f, clip
    ));
    cfire::gfx::emit_hatch_lines(st.cmds, rc.x, rc.y, rc.w, rc.h, spacing_pt, std::max(1.0f, border_w), hatch, clip);
    if (border_w > 0.0f && border.a > 0.001f) {
        detail::push_cmd_locked(st, cfire::gfx::make_rect_cmd(
            rc.x, rc.y, rc.w, rc.h, radius, radius, radius, radius, border_w, Color{0,0,0,0}, border, 0u, 0.0f, clip
        ));
    }
}

inline void push_scanlines(const Rect& rc, float spacing_pt, Color col) {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    cfire::gfx::emit_scanlines(st.cmds, rc.x, rc.y, rc.w, rc.h, spacing_pt, col, detail::active_clip_locked(st));
}

inline void push_text(
    float x, float y, float size_pt, Align align, std::int32_t font_id, Color col, std::string_view text
) {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    st.atlas.layout_glyphs(x, y, size_pt, align, font_id, text, detail::active_clip_locked(st), col, st.cmds);
}

[[nodiscard]] inline auto font_id(FontRole role) noexcept -> std::int32_t {
    return cfire::gfx::font_role_id(role);
}

[[nodiscard]] inline auto load_font(const std::filesystem::path& path) -> std::expected<std::int32_t, cfire::Error> {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    return st.atlas.load_font(path);
}

[[nodiscard]] inline auto load_font_bytes(std::span<const std::uint8_t> data)
    -> std::expected<std::int32_t, cfire::Error>
{
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    return st.atlas.load_font_bytes(std::vector<std::uint8_t>(data.begin(), data.end()));
}

[[nodiscard]] inline auto set_font(FontRole role, const std::filesystem::path& path)
    -> std::expected<void, cfire::Error>
{
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    return st.atlas.set_role_font(role, path);
}

[[nodiscard]] inline auto set_font_bytes(FontRole role, std::span<const std::uint8_t> data)
    -> std::expected<void, cfire::Error>
{
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    return st.atlas.set_role_font_bytes(role, std::vector<std::uint8_t>(data.begin(), data.end()));
}

[[nodiscard]] inline auto measure_text(std::string_view text, float size_pt, std::int32_t font_id = 0) -> TextMetrics {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    return st.atlas.measure_text(text, size_pt, font_id);
}

[[nodiscard]] inline auto wrap_text(
    std::string_view text, float max_width, float size_pt, std::int32_t font_id = 0
) -> std::vector<std::string> {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    return st.atlas.wrap_text(text, max_width, size_pt, font_id);
}

[[nodiscard]] inline auto upload_texture(const cfire::raster::Image& img) -> std::expected<std::int32_t, cfire::Error> {
    if (img.width <= 0 || img.height <= 0 ||
        img.pixels.size() < static_cast<std::size_t>(img.width) * static_cast<std::size_t>(img.height) * 4u) {
        return cfire::make_error("surface.upload_texture: invalid Image dimensions or pixel buffer");
    }
    std::int32_t slot = 0;
    {
        auto& st = detail::state();
        std::lock_guard<std::mutex> lk(st.mtx);
        slot = st.next_tex_slot++;
        detail::TextureSlotData td{};
        td.width = img.width;
        td.height = img.height;
        td.pixels = img.pixels;
        st.textures.emplace(slot, std::move(td));
    }
#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
    detail::ensure_apple_bridge_ready();
    cfire_apple_surface_upload_texture(slot, img.pixels.data(), img.width, img.height);
#endif
    return slot;
}

inline void free_texture(std::int32_t slot) noexcept {
    {
        auto& st = detail::state();
        std::lock_guard<std::mutex> lk(st.mtx);
        if (st.textures.erase(slot) > 0) {
            st.freed_tex_slots.push_back(slot);
        }
    }
#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
    cfire_apple_surface_free_texture(slot);
#endif
}

inline void push_texture(
    std::int32_t slot,
    const Rect& dst,
    Color tint = Color{1.0f, 1.0f, 1.0f, 1.0f},
    float corner_radius = 0.0f
) {
    if (slot <= 0) return;
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    detail::push_cmd_locked(st, cfire::gfx::make_texture_cmd(
        dst.x, dst.y, dst.w, dst.h,
        static_cast<std::uint32_t>(slot),
        0.0f, 0.0f, 1.0f, 1.0f,
        tint, corner_radius, detail::active_clip_locked(st)
    ));
}

[[nodiscard]] inline auto register_custom_effect(
    std::string_view name,
    std::string_view metal_fn_src,
    std::string_view glsl_fn_src = ""
) -> std::expected<std::int32_t, cfire::Error> {
    if (name.empty() || metal_fn_src.empty()) {
        return cfire::make_error("surface.register_custom_effect: effect name and Metal source must not be empty");
    }
    std::int32_t eff_id = 0;
    std::string msrc(metal_fn_src);
    {
        auto& st = detail::state();
        std::lock_guard<std::mutex> lk(st.mtx);
        eff_id = st.next_custom_id++;
        st.custom_effects.emplace(eff_id, detail::CustomEffectDef{
            std::string(name), msrc, std::string(glsl_fn_src)
        });
    }
#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
    detail::ensure_apple_bridge_ready();
    cfire_apple_surface_register_custom_effect(static_cast<std::uint32_t>(eff_id), msrc.c_str());
#endif
    return eff_id;
}

template <typename EvalFn>
inline void set_custom_cpu_fallback(std::int32_t effect_id, EvalFn cb) {
    if (effect_id <= 0) return;
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    st.custom_cpu_fallbacks[effect_id] = [cb = std::move(cb)](
        std::uint32_t,
        float local_x, float local_y,
        float size_w, float size_h,
        const cfire::gfx::DrawCmd& cmd,
        float time_sec,
        float aa
    ) -> cfire::gfx::Color {
        CustomEvalCtx ctx{};
        ctx.local_x = local_x;
        ctx.local_y = local_y;
        ctx.size_w = size_w;
        ctx.size_h = size_h;
        ctx.fill = Color{cmd.fill[0], cmd.fill[1], cmd.fill[2], cmd.fill[3]};
        ctx.border = Color{cmd.border[0], cmd.border[1], cmd.border[2], cmd.border[3]};
        ctx.p0_x = cmd.geom[0];
        ctx.p0_y = cmd.geom[1];
        ctx.p0_z = cmd.geom[2];
        ctx.p0_w = cmd.geom[3];
        ctx.p1_x = cmd.extra0;
        ctx.p1_y = cmd.extra1;
        ctx.time_sec = time_sec;
        ctx.aa = aa;
        return cb(ctx);
    };
}

[[nodiscard]] inline auto has_gpu_offscreen() noexcept -> bool {
#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
    return cfire_apple_surface_is_supported() != 0;
#else
    return false;
#endif
}

inline void push_custom(
    std::int32_t effect_id,
    const Rect& rc,
    Color col,
    Color border_col,
    float p0_x = 0.0f, float p0_y = 0.0f, float p0_z = 0.0f, float p0_w = 0.0f,
    float p1_x = 0.0f, float p1_y = 0.0f
) {
    if (effect_id <= 0) return;
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    detail::push_cmd_locked(st, cfire::gfx::make_custom_cmd(
        rc.x, rc.y, rc.w, rc.h,
        static_cast<std::uint32_t>(effect_id),
        col, border_col, p0_x, p0_y, p0_z, p0_w, p1_x, p1_y,
        detail::active_clip_locked(st)
    ));
}

// ============================================================================
// Headless / Offscreen Rendering & Runloop Entry
// ============================================================================

inline void init_headless(float width_pt = 430.0f, float height_pt = 932.0f, float scale = 2.0f) noexcept {
#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
    detail::ensure_apple_bridge_ready();
#endif
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    st.metrics.width_pt = std::max(1.0f, width_pt);
    st.metrics.height_pt = std::max(1.0f, height_pt);
    st.metrics.scale = std::clamp(scale, 0.5f, 4.0f);
    st.metrics.low_power_mode = is_low_power_mode();
    st.cmds.clear();
    st.clip_stack.clear();
    st.input_queue.clear();
}

inline void set_headless_metrics(float width_pt, float height_pt, float scale = 2.0f) noexcept {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    st.metrics.width_pt = std::max(1.0f, width_pt);
    st.metrics.height_pt = std::max(1.0f, height_pt);
    st.metrics.scale = std::clamp(scale, 0.5f, 4.0f);
}

inline void advance_headless_time(float dt_sec) noexcept {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    st.elapsed_sec += std::max(0.0f, dt_sec);
}

[[nodiscard]] inline auto headless_cmd_count() noexcept -> std::int32_t {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    return static_cast<std::int32_t>(st.cmds.size());
}

[[nodiscard]] inline auto render_offscreen(bool prefer_gpu = true)
    -> std::expected<cfire::raster::Image, cfire::Error>
{
    std::int32_t w_px = 0, h_px = 0;
    float scale = 2.0f;
    {
        auto& st = detail::state();
        std::lock_guard<std::mutex> lk(st.mtx);
        scale = std::clamp(st.metrics.scale, 0.5f, 4.0f);
        w_px = std::max<std::int32_t>(1, static_cast<std::int32_t>(std::round(st.metrics.width_pt * scale)));
        h_px = std::max<std::int32_t>(1, static_cast<std::int32_t>(std::round(st.metrics.height_pt * scale)));
    }

#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
    if (prefer_gpu && cfire_apple_surface_is_supported() != 0) {
        detail::ensure_apple_bridge_ready();
        cfire::raster::Image gpu_img = cfire::raster::create(w_px, h_px);
        if (cfire_apple_surface_render_offscreen(w_px, h_px, scale, gpu_img.pixels.data()) != 0) {
            return gpu_img;
        }
    }
#else
    (void)prefer_gpu;
#endif

    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    st.atlas.ensure_default_slot();
    std::unordered_map<std::uint32_t, cfire::gfx::RgbaTextureView> tex_views;
    for (const auto& [slot, td] : st.textures) {
        if (slot > 0 && !td.pixels.empty()) {
            tex_views.emplace(
                static_cast<std::uint32_t>(slot),
                cfire::gfx::RgbaTextureView{td.width, td.height, td.pixels.data()}
            );
        }
    }
    cfire::gfx::CustomCpuEvalFn custom_cb{};
    if (!st.custom_cpu_fallbacks.empty()) {
        auto map_copy = st.custom_cpu_fallbacks;
        custom_cb = [map_copy = std::move(map_copy)](
            std::uint32_t eff_id,
            float local_x, float local_y,
            float size_w, float size_h,
            const cfire::gfx::DrawCmd& cmd,
            float time_sec,
            float aa
        ) -> cfire::gfx::Color {
            auto it = map_copy.find(static_cast<std::int32_t>(eff_id));
            if (it == map_copy.end() || !it->second) {
                return cfire::gfx::Color{cmd.fill[0], cmd.fill[1], cmd.fill[2], cmd.fill[3]};
            }
            return it->second(eff_id, local_x, local_y, size_w, size_h, cmd, time_sec, aa);
        };
    }
    cfire::raster::Image cpu_img = cfire::raster::create(w_px, h_px, st.clear_color);
    cfire::gfx::render_commands_cpu(
        cpu_img.pixels, w_px, h_px, scale, st.clear_color, true,
        st.cmds, st.atlas, tex_views, (custom_cb ? &custom_cb : nullptr), st.elapsed_sec
    );
    return cpu_img;
}

inline void shutdown_headless() noexcept {
    auto& st = detail::state();
    std::lock_guard<std::mutex> lk(st.mtx);
    st.cmds.clear();
    st.clip_stack.clear();
    st.input_queue.clear();
}

template <typename FrameFn, typename LifecycleFn>
[[nodiscard]] inline auto run(
    std::string_view title,
    std::int32_t width,
    std::int32_t height,
    FrameFn&& on_frame,
    LifecycleFn&& on_lifecycle
) -> std::expected<void, cfire::Error> {
    if (!is_windowed_supported()) {
        return cfire::make_error("surface.run: windowed GPU surface is not supported in this environment");
    }
    {
        auto& st = detail::state();
        std::lock_guard<std::mutex> lk(st.mtx);
        st.on_frame = std::function<void(float)>(std::forward<FrameFn>(on_frame));
        st.on_lifecycle = std::function<void(bool)>(std::forward<LifecycleFn>(on_lifecycle));
        if (width > 0) st.metrics.width_pt = static_cast<float>(width);
        if (height > 0) st.metrics.height_pt = static_cast<float>(height);
    }
#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
    detail::ensure_apple_bridge_ready();
    std::string t_str(title);
    std::int32_t rc = cfire_apple_surface_run(t_str.c_str(), width, height);
    if (rc != 0) {
        return cfire::make_error(std::format("surface.run exited with status {}", rc));
    }
    return {};
#elif defined(_WIN32)
    return cfire::gfx::win32::run_window(
        title, width, height,
        &detail::gl_push_input_cb,
        &detail::gl_set_metrics_cb,
        [](float dt) { detail::gl_on_frame_cb(dt); },
        [](bool act) { detail::gl_on_lifecycle_cb(act); },
        [](auto&& fn) { detail::gl_pull_frame(std::forward<decltype(fn)>(fn)); },
        [](cfire::gfx::gl::GlRenderer& r) { detail::gl_sync_atlas(r); },
        [](cfire::gfx::gl::GlRenderer& r, std::int32_t s) { return detail::gl_lookup_tex(r, s); },
        [](std::uint32_t id) { return detail::gl_lookup_custom(id); },
        []() { return detail::gl_desired_fps(); }
    );
#elif defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    return cfire::gfx::wasm::run_window(
        title, width, height,
        &detail::gl_push_input_cb,
        &detail::gl_set_metrics_cb,
        [](float dt) { detail::gl_on_frame_cb(dt); },
        [](bool act) { detail::gl_on_lifecycle_cb(act); },
        []() {
            auto& h = cfire::gfx::wasm::detail::host();
            detail::gl_pull_frame([&](cfire::gfx::Color clear_col, float time_sec, std::span<const cfire::gfx::DrawCmd> cmds) {
                detail::gl_sync_atlas(h.renderer);
                h.renderer.render_frame(
                    h.width_pt, h.height_pt, h.scale, time_sec, clear_col, cmds,
                    [](cfire::gfx::gl::GlRenderer& r, std::int32_t s) { return detail::gl_lookup_tex(r, s); },
                    [](std::uint32_t id) { return detail::gl_lookup_custom(id); }
                );
            });
        },
        []() { return detail::gl_desired_fps(); }
    );
#elif defined(__linux__)
    return cfire::gfx::xlinux::run_window(
        title, width, height,
        &detail::gl_push_input_cb,
        &detail::gl_set_metrics_cb,
        [](float dt) { detail::gl_on_frame_cb(dt); },
        [](bool act) { detail::gl_on_lifecycle_cb(act); },
        [](auto&& fn) { detail::gl_pull_frame(std::forward<decltype(fn)>(fn)); },
        [](cfire::gfx::gl::GlRenderer& r) { detail::gl_sync_atlas(r); },
        [](cfire::gfx::gl::GlRenderer& r, std::int32_t s) { return detail::gl_lookup_tex(r, s); },
        [](std::uint32_t id) { return detail::gl_lookup_custom(id); },
        []() { return detail::gl_desired_fps(); }
    );
#else
    (void)title;
    return cfire::make_error("surface.run: no windowed backend registered on this platform");
#endif
}

} // namespace cfire::surface
