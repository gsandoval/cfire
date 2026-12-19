// runtime/src/gfx_surface.cpp — ext:gfx/surface C-ABI Implementation (libcfire_gfx_surface.a)

#include "../abi/cfire_gfx_surface_abi.h"
#include "../abi/cfire_abi_cpp.hpp"
#include "../core/gfx/draw_cmd.hpp"
#include "../core/gfx/font_atlas.hpp"
#include "../core/gfx/icons.hpp"
#include "../core/gfx/sdf_cpu.hpp"
#include "../core/os.hpp"
#include "../core/time.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <format>
#include <functional>
#include <memory>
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
#include "../core/gfx/surface_win32.hpp"
#elif defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
#include "../core/gfx/surface_wasm.hpp"
#elif defined(__linux__)
#include "../core/gfx/surface_linux.hpp"
#endif

namespace {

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

    std::deque<cfire_surface_input_event> input_queue{};
    cfire_surface_metrics metrics{430.0f, 932.0f, 2.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, false};
    cfire::gfx::Color clear_color{0.0f, 0.0f, 0.0f, 1.0f};
    float elapsed_sec = 0.0f;
    std::int32_t frame_mode = 0; // 0 = Adaptive, 1 = OnDemand, 2 = Continuous
    std::int32_t ambient_fps = 0;
    std::int32_t active_frames = 4;

    std::function<void(float)> on_frame{};
    std::function<void(bool)> on_lifecycle{};
    bool callbacks_registered = false;
};

auto state() -> SurfaceState& {
    static SurfaceState st{};
    return st;
}

auto active_clip_locked(const SurfaceState& st) noexcept -> std::array<float, 4> {
    return st.clip_stack.empty() ? cfire::gfx::kUnclippedBounds : st.clip_stack.back();
}

void push_cmd_locked(SurfaceState& st, const cfire::gfx::DrawCmd& cmd) {
    if (cfire::gfx::clip_intersects(cmd)) {
        st.cmds.push_back(cmd);
    }
}

#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
void apple_on_frame_cb(float dt) {
    std::function<void(float)> cb;
    {
        std::lock_guard<std::mutex> lk(state().mtx);
        state().elapsed_sec += std::clamp(dt, 0.0f, 0.25f);
        cb = state().on_frame;
    }
    if (cb) cb(dt);
}

void apple_on_lifecycle_cb(std::int32_t active) {
    std::function<void(bool)> cb;
    {
        std::lock_guard<std::mutex> lk(state().mtx);
        cb = state().on_lifecycle;
    }
    if (cb) cb(active != 0);
}

void apple_on_input_cb(
    std::int32_t kind, float x, float y, float dx, float dy, std::int32_t key_code, std::int64_t ts_us
) {
    std::lock_guard<std::mutex> lk(state().mtx);
    if (state().input_queue.size() < 256) {
        state().input_queue.push_back(cfire_surface_input_event{kind, x, y, dx, dy, key_code, ts_us});
    }
}

void apple_on_metrics_cb(
    float w_pt, float h_pt, float scale, float top, float bottom, float left, float right,
    std::int32_t dark, std::int32_t low_power
) {
    std::lock_guard<std::mutex> lk(state().mtx);
    state().metrics = cfire_surface_metrics{
        w_pt, h_pt, scale, top, bottom, left, right,
        dark != 0, low_power != 0
    };
}

void apple_on_get_frame_cb(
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

void apple_on_sync_atlas_cb(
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

void apple_on_get_tex_cb(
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

void ensure_apple_bridge_ready() {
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
void gl_on_frame_cb(float dt) {
    std::function<void(float)> cb;
    {
        std::lock_guard<std::mutex> lk(state().mtx);
        state().elapsed_sec += std::clamp(dt, 0.0f, 0.25f);
        if (state().active_frames > 0) --state().active_frames;
        cb = state().on_frame;
    }
    if (cb) cb(dt);
}

void gl_on_lifecycle_cb(bool active) {
    std::function<void(bool)> cb;
    {
        std::lock_guard<std::mutex> lk(state().mtx);
        if (active) state().active_frames = std::max<std::int32_t>(state().active_frames, 3);
        cb = state().on_lifecycle;
    }
    if (cb) cb(active);
}

void gl_push_input_cb(
    std::int32_t kind, float x, float y, float dx, float dy, std::int32_t key_code
) {
    std::int64_t ts = cfire::time::now_us();
    std::lock_guard<std::mutex> lk(state().mtx);
    if (state().input_queue.size() < 256) {
        state().input_queue.push_back(cfire_surface_input_event{kind, x, y, dx, dy, key_code, ts});
    }
    state().active_frames = std::max<std::int32_t>(state().active_frames, 2);
}

void gl_set_metrics_cb(float w_pt, float h_pt, float scale, bool low_power) {
    std::lock_guard<std::mutex> lk(state().mtx);
    state().metrics.width_pt = w_pt;
    state().metrics.height_pt = h_pt;
    state().metrics.scale = scale;
    state().metrics.low_power_mode = low_power;
    state().active_frames = std::max<std::int32_t>(state().active_frames, 2);
}

auto gl_desired_fps() noexcept -> int {
    std::lock_guard<std::mutex> lk(state().mtx);
    if (state().frame_mode == 2) return state().metrics.low_power_mode ? 60 : 120;
    if (state().active_frames > 0) return state().metrics.low_power_mode ? 60 : 120;
    if (state().ambient_fps > 0) {
        return state().metrics.low_power_mode ? std::min<int>(state().ambient_fps, 30) : static_cast<int>(state().ambient_fps);
    }
    return 0;
}

template <typename Fn>
void gl_pull_frame(Fn&& fn) {
    cfire::gfx::Color clear_col{};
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

void gl_sync_atlas(cfire::gfx::gl::GlRenderer& renderer) {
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

auto gl_lookup_tex(cfire::gfx::gl::GlRenderer& renderer, std::int32_t slot) -> unsigned int {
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

auto gl_lookup_custom(std::uint32_t eff_id) -> std::string {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    auto it = st.custom_effects.find(static_cast<std::int32_t>(eff_id));
    if (it == st.custom_effects.end()) return {};
    return it->second.glsl_src;
}
#endif

} // namespace

extern "C" {

bool cfire_surface_is_windowed_supported(void) {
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

bool cfire_surface_is_low_power_mode(void) {
#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
    return cfire_apple_surface_is_low_power_mode() != 0;
#elif defined(_WIN32)
    return cfire::gfx::win32::is_low_power();
#else
    return false;
#endif
}

void cfire_surface_set_frame_mode(int32_t mode) {
    std::int32_t act = 0, amb = 0;
    {
        auto& st = state();
        std::lock_guard<std::mutex> lk(st.mtx);
        st.frame_mode = mode;
        st.active_frames = std::max<std::int32_t>(st.active_frames, 2);
        act = st.active_frames;
        amb = st.ambient_fps;
    }
#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
    cfire_apple_surface_wake(mode, act, amb, 1);
#elif defined(_WIN32)
    (void)act; (void)amb;
    cfire::gfx::win32::wake_loop();
#else
    (void)act; (void)amb;
#endif
}

void cfire_surface_request_redraw(void) {
    std::int32_t m = 0, act = 1, amb = 0;
    {
        auto& st = state();
        std::lock_guard<std::mutex> lk(st.mtx);
        m = st.frame_mode;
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

void cfire_surface_request_active_frames(int32_t frames) {
    std::int32_t clamped = std::clamp<std::int32_t>(frames, 1, 240);
    std::int32_t m = 0, act = clamped, amb = 0;
    {
        auto& st = state();
        std::lock_guard<std::mutex> lk(st.mtx);
        st.active_frames = std::max(st.active_frames, clamped);
        m = st.frame_mode;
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

void cfire_surface_request_ambient_fps(int32_t fps) {
    std::int32_t clamped = std::clamp<std::int32_t>(fps, 0, 120);
    std::int32_t m = 0, act = 0;
    {
        auto& st = state();
        std::lock_guard<std::mutex> lk(st.mtx);
        st.ambient_fps = clamped;
        m = st.frame_mode;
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

cfire_surface_metrics cfire_surface_metrics_get(void) {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    return st.metrics;
}

cfire_surface_input_event cfire_surface_pop_input(void) {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    if (st.input_queue.empty()) return cfire_surface_input_event{};
    cfire_surface_input_event ev = st.input_queue.front();
    st.input_queue.pop_front();
    return ev;
}

void cfire_surface_inject_touch(
    int32_t kind,
    float x, float y,
    float dx, float dy,
    int32_t key_code
) {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    if (st.input_queue.size() < 256) {
        st.input_queue.push_back(cfire_surface_input_event{
            kind, x, y, dx, dy, key_code, cfire::time::now_us()
        });
    }
}

void cfire_surface_begin_frame(float cr, float cg, float cb, float ca) {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    st.cmds.clear();
    st.clip_stack.clear();
    st.clear_color = cfire::gfx::Color{cr, cg, cb, ca};
}

void cfire_surface_push_clip(float x, float y, float w, float h) {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    auto next = cfire::gfx::make_clip(x, y, w, h);
    if (!st.clip_stack.empty()) {
        const auto& prev = st.clip_stack.back();
        next[0] = std::max(next[0], prev[0]);
        next[1] = std::max(next[1], prev[1]);
        next[2] = std::min(next[2], prev[2]);
        next[3] = std::min(next[3], prev[3]);
    }
    st.clip_stack.push_back(next);
}

void cfire_surface_pop_clip(void) {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    if (!st.clip_stack.empty()) {
        st.clip_stack.pop_back();
    }
}

void cfire_surface_push_cmd(const void* draw_cmd_96b) {
    if (!draw_cmd_96b) return;
    cfire::gfx::DrawCmd cmd{};
    std::memcpy(&cmd, draw_cmd_96b, sizeof(cfire::gfx::DrawCmd));
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    cfire::gfx::assign_clip(cmd, active_clip_locked(st));
    push_cmd_locked(st, cmd);
}

void cfire_surface_push_arc(
    float x0, float y0, float cx, float cy, float x1, float y1,
    float thickness,
    float r, float g, float b, float a,
    bool dashed,
    bool arrowhead
) {
    cfire::gfx::Color col{r, g, b, a};
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    const auto clip = active_clip_locked(st);
    push_cmd_locked(st, cfire::gfx::make_quad_bezier_cmd(
        x0, y0, cx, cy, x1, y1, thickness, col, dashed, 0.0f, clip
    ));
    if (arrowhead) {
        cfire::gfx::emit_arrowhead(st.cmds, x1, y1, x1 - cx, y1 - cy, std::max(7.0f, thickness * 3.5f), thickness, col, clip);
    }
}

void cfire_surface_push_icon(
    float cx, float cy, float size_pt, int32_t icon_id, float thickness,
    float r, float g, float b, float a
) {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    cfire::gfx::emit_icon(
        st.cmds, cx, cy, size_pt, static_cast<cfire::gfx::Icon>(icon_id),
        thickness, cfire::gfx::Color{r, g, b, a}, active_clip_locked(st)
    );
}

void cfire_surface_push_grid(
    float x, float y, float w, float h, float step_pt, float thickness,
    float r, float g, float b, float a
) {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    cfire::gfx::emit_grid_lines(
        st.cmds, x, y, w, h, step_pt, thickness,
        cfire::gfx::Color{r, g, b, a}, active_clip_locked(st)
    );
}

void cfire_surface_push_hatch_rect(
    float x, float y, float w, float h,
    float radius, float border_w, float spacing_pt,
    float fr, float fg, float fb, float fa,
    float hr, float hg, float hb, float ha,
    float br, float bg, float bb, float ba
) {
    cfire::gfx::Color fill{fr, fg, fb, fa};
    cfire::gfx::Color hatch{hr, hg, hb, ha};
    cfire::gfx::Color border{br, bg, bb, ba};
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    const auto clip = active_clip_locked(st);
    push_cmd_locked(st, cfire::gfx::make_rect_cmd(
        x, y, w, h, radius, radius, radius, radius, 0.0f, fill, cfire::gfx::Color{0, 0, 0, 0}, 0u, 0.0f, clip
    ));
    cfire::gfx::emit_hatch_lines(st.cmds, x, y, w, h, spacing_pt, std::max(1.0f, border_w), hatch, clip);
    if (border_w > 0.0f && border.a > 0.001f) {
        push_cmd_locked(st, cfire::gfx::make_rect_cmd(
            x, y, w, h, radius, radius, radius, radius, border_w, cfire::gfx::Color{0, 0, 0, 0}, border, 0u, 0.0f, clip
        ));
    }
}

void cfire_surface_push_scanlines(
    float x, float y, float w, float h, float spacing_pt,
    float r, float g, float b, float a
) {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    cfire::gfx::emit_scanlines(
        st.cmds, x, y, w, h, spacing_pt, cfire::gfx::Color{r, g, b, a}, active_clip_locked(st)
    );
}

void cfire_surface_push_text(
    float x, float y, float size_pt, int32_t align, int32_t font_id,
    float r, float g, float b, float a,
    cfire_str_view text
) {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    st.atlas.layout_glyphs(
        x, y, size_pt, static_cast<cfire::gfx::Align>(align), font_id,
        cfire::abi::to_sv(text), active_clip_locked(st),
        cfire::gfx::Color{r, g, b, a}, st.cmds
    );
}

int32_t cfire_surface_font_id(int32_t role) {
    return cfire::gfx::font_role_id(static_cast<cfire::gfx::FontRole>(role));
}

cfire_status_t cfire_surface_load_font(cfire_str_view path, int32_t* out_id, cfire_error* out_err) {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    auto res = st.atlas.load_font(std::filesystem::path(cfire::abi::to_sv(path)));
    if (!res) {
        cfire::abi::set_err(out_err, res.error());
        return res.error().code() != 0 ? res.error().code() : 1;
    }
    if (out_id) *out_id = *res;
    return CFIRE_OK;
}

cfire_status_t cfire_surface_load_font_bytes(cfire_bytes_view data, int32_t* out_id, cfire_error* out_err) {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    std::vector<std::uint8_t> buf;
    if (data.ptr && data.len > 0) buf.assign(data.ptr, data.ptr + data.len);
    auto res = st.atlas.load_font_bytes(std::move(buf));
    if (!res) {
        cfire::abi::set_err(out_err, res.error());
        return res.error().code() != 0 ? res.error().code() : 1;
    }
    if (out_id) *out_id = *res;
    return CFIRE_OK;
}

cfire_status_t cfire_surface_set_font(int32_t role, cfire_str_view path, cfire_error* out_err) {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    auto res = st.atlas.set_role_font(
        static_cast<cfire::gfx::FontRole>(role),
        std::filesystem::path(cfire::abi::to_sv(path)));
    if (!res) {
        cfire::abi::set_err(out_err, res.error());
        return res.error().code() != 0 ? res.error().code() : 1;
    }
    return CFIRE_OK;
}

cfire_status_t cfire_surface_set_font_bytes(int32_t role, cfire_bytes_view data, cfire_error* out_err) {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    std::vector<std::uint8_t> buf;
    if (data.ptr && data.len > 0) buf.assign(data.ptr, data.ptr + data.len);
    auto res = st.atlas.set_role_font_bytes(static_cast<cfire::gfx::FontRole>(role), std::move(buf));
    if (!res) {
        cfire::abi::set_err(out_err, res.error());
        return res.error().code() != 0 ? res.error().code() : 1;
    }
    return CFIRE_OK;
}

cfire_surface_text_metrics cfire_surface_measure_text(cfire_str_view text, float size_pt, int32_t font_id) {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    auto m = st.atlas.measure_text(cfire::abi::to_sv(text), size_pt, font_id);
    return cfire_surface_text_metrics{m.width, m.height, m.ascent, m.descent};
}

void cfire_surface_wrap_text(
    cfire_str_view text,
    float max_width,
    float size_pt,
    int32_t font_id,
    cfire_owned_str** out_lines,
    size_t* out_count
) {
    if (out_lines) *out_lines = nullptr;
    if (out_count) *out_count = 0;
    auto& st = state();
    std::vector<std::string> wrapped;
    {
        std::lock_guard<std::mutex> lk(st.mtx);
        wrapped = st.atlas.wrap_text(cfire::abi::to_sv(text), max_width, size_pt, font_id);
    }
    if (!out_lines || !out_count || wrapped.empty()) return;
    auto* arr = static_cast<cfire_owned_str*>(cfire_alloc(wrapped.size() * sizeof(cfire_owned_str), alignof(cfire_owned_str)));
    if (!arr) return;
    for (std::size_t i = 0; i < wrapped.size(); ++i) {
        arr[i] = cfire_owned_str_copy(wrapped[i].data(), wrapped[i].size());
    }
    *out_lines = arr;
    *out_count = wrapped.size();
}

void cfire_surface_free_wrapped_lines(cfire_owned_str* lines, size_t count) {
    if (!lines) return;
    for (std::size_t i = 0; i < count; ++i) {
        cfire_owned_str_free(&lines[i]);
    }
    cfire_free(lines, count * sizeof(cfire_owned_str), alignof(cfire_owned_str));
}

cfire_status_t cfire_surface_upload_texture(
    int32_t width,
    int32_t height,
    const uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t* out_slot,
    cfire_error* out_err
) {
    if (!pixels_rgba8 || width <= 0 || height <= 0 ||
        pixels_len < static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u) {
        cfire::abi::set_err(out_err, "surface.upload_texture: invalid Image dimensions or pixel buffer", 1);
        return 1;
    }
    std::int32_t slot = 0;
    const std::size_t need = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u;
    {
        auto& st = state();
        std::lock_guard<std::mutex> lk(st.mtx);
        slot = st.next_tex_slot++;
        TextureSlotData td{};
        td.width = width;
        td.height = height;
        td.pixels.assign(pixels_rgba8, pixels_rgba8 + need);
        st.textures.emplace(slot, std::move(td));
    }
#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
    ensure_apple_bridge_ready();
    cfire_apple_surface_upload_texture(slot, pixels_rgba8, width, height);
#endif
    if (out_slot) *out_slot = slot;
    return CFIRE_OK;
}

void cfire_surface_free_texture(int32_t slot) {
    {
        auto& st = state();
        std::lock_guard<std::mutex> lk(st.mtx);
        if (st.textures.erase(slot) > 0) {
            st.freed_tex_slots.push_back(slot);
        }
    }
#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
    cfire_apple_surface_free_texture(slot);
#endif
}

void cfire_surface_push_texture(
    int32_t slot,
    float x, float y, float w, float h,
    float tr, float tg, float tb, float ta,
    float corner_radius
) {
    if (slot <= 0) return;
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    push_cmd_locked(st, cfire::gfx::make_texture_cmd(
        x, y, w, h,
        static_cast<std::uint32_t>(slot),
        0.0f, 0.0f, 1.0f, 1.0f,
        cfire::gfx::Color{tr, tg, tb, ta}, corner_radius, active_clip_locked(st)
    ));
}

cfire_status_t cfire_surface_register_custom_effect(
    cfire_str_view name,
    cfire_str_view metal_fn_src,
    cfire_str_view glsl_fn_src,
    int32_t* out_id,
    cfire_error* out_err
) {
    auto name_sv = cfire::abi::to_sv(name);
    auto m_sv = cfire::abi::to_sv(metal_fn_src);
    auto g_sv = cfire::abi::to_sv(glsl_fn_src);
    if (name_sv.empty() || m_sv.empty()) {
        cfire::abi::set_err(out_err, "surface.register_custom_effect: effect name and Metal source must not be empty", 1);
        return 1;
    }
    std::int32_t eff_id = 0;
    std::string msrc(m_sv);
    {
        auto& st = state();
        std::lock_guard<std::mutex> lk(st.mtx);
        eff_id = st.next_custom_id++;
        st.custom_effects.emplace(eff_id, CustomEffectDef{
            std::string(name_sv), msrc, std::string(g_sv)
        });
    }
#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
    ensure_apple_bridge_ready();
    cfire_apple_surface_register_custom_effect(static_cast<std::uint32_t>(eff_id), msrc.c_str());
#endif
    if (out_id) *out_id = eff_id;
    return CFIRE_OK;
}

void cfire_surface_set_custom_cpu_fallback(
    int32_t effect_id,
    cfire_surface_custom_eval_fn fn,
    void* ctx,
    cfire_drop_fn drop
) {
    if (effect_id <= 0 || !fn) {
        if (drop && ctx) drop(ctx);
        return;
    }
    std::shared_ptr<void> shared_ctx(ctx, [drop](void* p) {
        if (drop && p) drop(p);
    });
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    st.custom_cpu_fallbacks[effect_id] = [fn, shared_ctx = std::move(shared_ctx)](
        std::uint32_t,
        float local_x, float local_y,
        float size_w, float size_h,
        const cfire::gfx::DrawCmd& cmd,
        float time_sec,
        float aa
    ) -> cfire::gfx::Color {
        cfire_surface_custom_eval_ctx ec{};
        ec.local_x = local_x;
        ec.local_y = local_y;
        ec.size_w = size_w;
        ec.size_h = size_h;
        ec.fill_r = cmd.fill[0];
        ec.fill_g = cmd.fill[1];
        ec.fill_b = cmd.fill[2];
        ec.fill_a = cmd.fill[3];
        ec.border_r = cmd.border[0];
        ec.border_g = cmd.border[1];
        ec.border_b = cmd.border[2];
        ec.border_a = cmd.border[3];
        ec.p0_x = cmd.geom[0];
        ec.p0_y = cmd.geom[1];
        ec.p0_z = cmd.geom[2];
        ec.p0_w = cmd.geom[3];
        ec.p1_x = cmd.extra0;
        ec.p1_y = cmd.extra1;
        ec.time_sec = time_sec;
        ec.aa = aa;
        float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;
        fn(shared_ctx.get(), &ec, &r, &g, &b, &a);
        return cfire::gfx::Color{r, g, b, a};
    };
}

bool cfire_surface_has_gpu_offscreen(void) {
#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
    return cfire_apple_surface_is_supported() != 0;
#else
    return false;
#endif
}

void cfire_surface_push_custom(
    int32_t effect_id,
    float x, float y, float w, float h,
    float fr, float fg, float fb, float fa,
    float br, float bg, float bb, float ba,
    float p0_x, float p0_y, float p0_z, float p0_w,
    float p1_x, float p1_y
) {
    if (effect_id <= 0) return;
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    push_cmd_locked(st, cfire::gfx::make_custom_cmd(
        x, y, w, h,
        static_cast<std::uint32_t>(effect_id),
        cfire::gfx::Color{fr, fg, fb, fa},
        cfire::gfx::Color{br, bg, bb, ba},
        p0_x, p0_y, p0_z, p0_w, p1_x, p1_y,
        active_clip_locked(st)
    ));
}

void cfire_surface_init_headless(float width_pt, float height_pt, float scale) {
#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
    ensure_apple_bridge_ready();
#endif
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    st.metrics.width_pt = std::max(1.0f, width_pt);
    st.metrics.height_pt = std::max(1.0f, height_pt);
    st.metrics.scale = std::clamp(scale, 0.5f, 4.0f);
    st.metrics.low_power_mode = cfire_surface_is_low_power_mode();
    st.cmds.clear();
    st.clip_stack.clear();
    st.input_queue.clear();
}

void cfire_surface_set_headless_metrics(float width_pt, float height_pt, float scale) {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    st.metrics.width_pt = std::max(1.0f, width_pt);
    st.metrics.height_pt = std::max(1.0f, height_pt);
    st.metrics.scale = std::clamp(scale, 0.5f, 4.0f);
}

void cfire_surface_advance_headless_time(float dt_sec) {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    st.elapsed_sec += std::max(0.0f, dt_sec);
}

int32_t cfire_surface_headless_cmd_count(void) {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    return static_cast<std::int32_t>(st.cmds.size());
}

cfire_status_t cfire_surface_render_offscreen(
    bool prefer_gpu,
    int32_t* out_w,
    int32_t* out_h,
    cfire_owned_bytes* out_pixels,
    cfire_error* out_err
) {
    (void)out_err;
    std::int32_t w_px = 0, h_px = 0;
    float scale = 2.0f;
    {
        auto& st = state();
        std::lock_guard<std::mutex> lk(st.mtx);
        scale = std::clamp(st.metrics.scale, 0.5f, 4.0f);
        w_px = std::max<std::int32_t>(1, static_cast<std::int32_t>(std::round(st.metrics.width_pt * scale)));
        h_px = std::max<std::int32_t>(1, static_cast<std::int32_t>(std::round(st.metrics.height_pt * scale)));
    }
    const std::size_t need = static_cast<std::size_t>(w_px) * static_cast<std::size_t>(h_px) * 4u;

#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
    if (prefer_gpu && cfire_apple_surface_is_supported() != 0) {
        ensure_apple_bridge_ready();
        cfire_owned_bytes gpu_px = cfire_owned_bytes_alloc(need);
        if (gpu_px.ptr) {
            std::memset(gpu_px.ptr, 0, need);
            gpu_px.len = need;
            if (cfire_apple_surface_render_offscreen(w_px, h_px, scale, gpu_px.ptr) != 0) {
                if (out_w) *out_w = w_px;
                if (out_h) *out_h = h_px;
                if (out_pixels) *out_pixels = gpu_px;
                else cfire_owned_bytes_free(&gpu_px);
                return CFIRE_OK;
            }
            cfire_owned_bytes_free(&gpu_px);
        }
    }
#else
    (void)prefer_gpu;
#endif

    auto& st = state();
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
    std::vector<std::uint8_t> cpu_px(need, 0);
    cfire::gfx::render_commands_cpu(
        cpu_px, w_px, h_px, scale, st.clear_color, true,
        st.cmds, st.atlas, tex_views, (custom_cb ? &custom_cb : nullptr), st.elapsed_sec
    );
    if (out_w) *out_w = w_px;
    if (out_h) *out_h = h_px;
    if (out_pixels) {
        *out_pixels = cfire_owned_bytes_alloc(need);
        if (out_pixels->ptr) {
            std::memcpy(out_pixels->ptr, cpu_px.data(), need);
            out_pixels->len = need;
        }
    }
    return CFIRE_OK;
}

void cfire_surface_shutdown_headless(void) {
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    st.cmds.clear();
    st.clip_stack.clear();
    st.input_queue.clear();
}

cfire_status_t cfire_surface_run(
    cfire_str_view title,
    int32_t width,
    int32_t height,
    cfire_surface_frame_fn on_frame,
    void* frame_ctx,
    cfire_drop_fn frame_drop,
    cfire_surface_lifecycle_fn on_lifecycle,
    void* life_ctx,
    cfire_drop_fn life_drop,
    cfire_error* out_err
) {
    std::shared_ptr<void> shared_frame(frame_ctx, [frame_drop](void* p) {
        if (frame_drop && p) frame_drop(p);
    });
    std::shared_ptr<void> shared_life(life_ctx, [life_drop](void* p) {
        if (life_drop && p) life_drop(p);
    });
    if (!cfire_surface_is_windowed_supported()) {
        cfire::abi::set_err(out_err, "surface.run: windowed GPU surface is not supported in this environment", 1);
        return 1;
    }
    {
        auto& st = state();
        std::lock_guard<std::mutex> lk(st.mtx);
        if (on_frame) {
            st.on_frame = [on_frame, shared_frame = std::move(shared_frame)](float dt) {
                on_frame(shared_frame.get(), dt);
            };
        } else {
            st.on_frame = {};
        }
        if (on_lifecycle) {
            st.on_lifecycle = [on_lifecycle, shared_life = std::move(shared_life)](bool act) {
                on_lifecycle(shared_life.get(), act);
            };
        } else {
            st.on_lifecycle = {};
        }
        if (width > 0) st.metrics.width_pt = static_cast<float>(width);
        if (height > 0) st.metrics.height_pt = static_cast<float>(height);
    }
#if defined(__APPLE__) && defined(CFIRE_APPLE_SURFACE_SWIFT)
    ensure_apple_bridge_ready();
    std::string t_str(cfire::abi::to_sv(title));
    std::int32_t rc = cfire_apple_surface_run(t_str.c_str(), width, height);
    if (rc != 0) {
        cfire::abi::set_err(out_err, std::format("surface.run exited with status {}", rc), 1);
        return 1;
    }
    return CFIRE_OK;
#elif defined(_WIN32)
    auto res = cfire::gfx::win32::run_window(
        cfire::abi::to_sv(title), width, height,
        &gl_push_input_cb,
        &gl_set_metrics_cb,
        [](float dt) { gl_on_frame_cb(dt); },
        [](bool act) { gl_on_lifecycle_cb(act); },
        [](auto&& fn) { gl_pull_frame(std::forward<decltype(fn)>(fn)); },
        [](cfire::gfx::gl::GlRenderer& r) { gl_sync_atlas(r); },
        [](cfire::gfx::gl::GlRenderer& r, std::int32_t s) { return gl_lookup_tex(r, s); },
        [](std::uint32_t id) { return gl_lookup_custom(id); },
        []() { return gl_desired_fps(); }
    );
    if (!res) {
        cfire::abi::set_err(out_err, res.error());
        return res.error().code() != 0 ? res.error().code() : 1;
    }
    return CFIRE_OK;
#elif defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    auto res = cfire::gfx::wasm::run_window(
        cfire::abi::to_sv(title), width, height,
        &gl_push_input_cb,
        &gl_set_metrics_cb,
        [](float dt) { gl_on_frame_cb(dt); },
        [](bool act) { gl_on_lifecycle_cb(act); },
        []() {
            auto& h = cfire::gfx::wasm::detail::host();
            gl_pull_frame([&](cfire::gfx::Color clear_col, float time_sec, std::span<const cfire::gfx::DrawCmd> cmds) {
                gl_sync_atlas(h.renderer);
                h.renderer.render_frame(
                    h.width_pt, h.height_pt, h.scale, time_sec, clear_col, cmds,
                    [](cfire::gfx::gl::GlRenderer& r, std::int32_t s) { return gl_lookup_tex(r, s); },
                    [](std::uint32_t id) { return gl_lookup_custom(id); }
                );
            });
        },
        []() { return gl_desired_fps(); }
    );
    if (!res) {
        cfire::abi::set_err(out_err, res.error());
        return res.error().code() != 0 ? res.error().code() : 1;
    }
    return CFIRE_OK;
#elif defined(__linux__)
    auto res = cfire::gfx::xlinux::run_window(
        cfire::abi::to_sv(title), width, height,
        &gl_push_input_cb,
        &gl_set_metrics_cb,
        [](float dt) { gl_on_frame_cb(dt); },
        [](bool act) { gl_on_lifecycle_cb(act); },
        [](auto&& fn) { gl_pull_frame(std::forward<decltype(fn)>(fn)); },
        [](cfire::gfx::gl::GlRenderer& r) { gl_sync_atlas(r); },
        [](cfire::gfx::gl::GlRenderer& r, std::int32_t s) { return gl_lookup_tex(r, s); },
        [](std::uint32_t id) { return gl_lookup_custom(id); },
        []() { return gl_desired_fps(); }
    );
    if (!res) {
        cfire::abi::set_err(out_err, res.error());
        return res.error().code() != 0 ? res.error().code() : 1;
    }
    return CFIRE_OK;
#else
    (void)title; (void)width; (void)height;
    cfire::abi::set_err(out_err, "surface.run: no windowed backend registered on this platform", 1);
    return 1;
#endif
}

extern "C" cfire_status_t cfire_ll_surface_run(
    const char* title_ptr,
    size_t title_len,
    int32_t width,
    int32_t height,
    cfire_surface_frame_fn on_frame,
    void* frame_ctx,
    cfire_drop_fn frame_drop,
    cfire_surface_lifecycle_fn on_lifecycle,
    void* life_ctx,
    cfire_drop_fn life_drop,
    cfire_error* out_err
) {
    cfire_str_view title{ title_ptr, title_len };
    return cfire_surface_run(title, width, height, on_frame, frame_ctx, frame_drop, on_lifecycle, life_ctx, life_drop, out_err);
}

void cfire_surface_push_rect(
    float x, float y, float w, float h,
    float radius, float border_w,
    float fr, float fg, float fb, float fa,
    float br, float bg, float bb, float ba
) {
    auto cmd = cfire::gfx::make_rect_cmd(
        x, y, w, h, radius, radius, radius, radius, border_w,
        cfire::gfx::Color{fr, fg, fb, fa}, cfire::gfx::Color{br, bg, bb, ba}
    );
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    cfire::gfx::assign_clip(cmd, active_clip_locked(st));
    push_cmd_locked(st, cmd);
}

void cfire_surface_push_rounded_rect(
    float x, float y, float w, float h,
    float r_tl, float r_tr, float r_br, float r_bl, float border_w,
    float fr, float fg, float fb, float fa,
    float br, float bg, float bb, float ba
) {
    auto cmd = cfire::gfx::make_rect_cmd(
        x, y, w, h, r_tl, r_tr, r_br, r_bl, border_w,
        cfire::gfx::Color{fr, fg, fb, fa}, cfire::gfx::Color{br, bg, bb, ba}
    );
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    cfire::gfx::assign_clip(cmd, active_clip_locked(st));
    push_cmd_locked(st, cmd);
}

void cfire_surface_push_dashed_rect(
    float x, float y, float w, float h,
    float radius, float border_w, float dash_len,
    float fr, float fg, float fb, float fa,
    float br, float bg, float bb, float ba
) {
    auto cmd = cfire::gfx::make_rect_cmd(
        x, y, w, h, radius, radius, radius, radius, border_w,
        cfire::gfx::Color{fr, fg, fb, fa}, cfire::gfx::Color{br, bg, bb, ba},
        cfire::gfx::CMD_FLAG_DASHED, dash_len
    );
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    cfire::gfx::assign_clip(cmd, active_clip_locked(st));
    push_cmd_locked(st, cmd);
}

void cfire_surface_push_glow_rect(
    float x, float y, float w, float h,
    float radius, float spread,
    float r, float g, float b, float a
) {
    auto cmd = cfire::gfx::make_rect_cmd(
        x, y, w, h, radius, radius, radius, radius, 0.0f,
        cfire::gfx::Color{r, g, b, a}, cfire::gfx::Color{0, 0, 0, 0},
        cfire::gfx::CMD_FLAG_GLOW, spread
    );
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    cfire::gfx::assign_clip(cmd, active_clip_locked(st));
    push_cmd_locked(st, cmd);
}

void cfire_surface_push_circle(
    float cx, float cy, float radius, float border_w,
    float fr, float fg, float fb, float fa,
    float br, float bg, float bb, float ba
) {
    auto cmd = cfire::gfx::make_circle_cmd(
        cx, cy, radius, border_w,
        cfire::gfx::Color{fr, fg, fb, fa}, cfire::gfx::Color{br, bg, bb, ba}
    );
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    cfire::gfx::assign_clip(cmd, active_clip_locked(st));
    push_cmd_locked(st, cmd);
}

void cfire_surface_push_dashed_circle(
    float cx, float cy, float radius, float border_w,
    float dash_count, float rot_rad,
    float fr, float fg, float fb, float fa,
    float br, float bg, float bb, float ba
) {
    auto cmd = cfire::gfx::make_circle_cmd(
        cx, cy, radius, border_w,
        cfire::gfx::Color{fr, fg, fb, fa}, cfire::gfx::Color{br, bg, bb, ba},
        cfire::gfx::CMD_FLAG_DASHED, dash_count, rot_rad
    );
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    cfire::gfx::assign_clip(cmd, active_clip_locked(st));
    push_cmd_locked(st, cmd);
}

void cfire_surface_push_line(
    float x1, float y1, float x2, float y2,
    float thickness,
    float r, float g, float b, float a,
    bool dashed
) {
    auto cmd = cfire::gfx::make_line_cmd(
        x1, y1, x2, y2, thickness, cfire::gfx::Color{r, g, b, a},
        dashed ? cfire::gfx::CMD_FLAG_DASHED : 0u
    );
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    cfire::gfx::assign_clip(cmd, active_clip_locked(st));
    push_cmd_locked(st, cmd);
}

void cfire_surface_push_glow_line(
    float x1, float y1, float x2, float y2,
    float core_w, float bloom_r, int32_t cadence, bool casing,
    float r, float g, float b, float a
) {
    std::uint32_t flags = cfire::gfx::CMD_FLAG_GLOW;
    if (casing) flags |= cfire::gfx::CMD_FLAG_CASING;
    const std::uint32_t cad = static_cast<std::uint32_t>(std::clamp<std::int32_t>(cadence, 0, 15));
    flags |= (cad << cfire::gfx::CMD_CADENCE_SHIFT);
    auto cmd = cfire::gfx::make_line_cmd(x1, y1, x2, y2, core_w, cfire::gfx::Color{r, g, b, a}, flags, bloom_r);
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    cfire::gfx::assign_clip(cmd, active_clip_locked(st));
    push_cmd_locked(st, cmd);
}

void cfire_surface_push_tri(
    float x0, float y0, float x1, float y1, float x2, float y2,
    float r, float g, float b, float a
) {
    auto cmd = cfire::gfx::make_tri_cmd(x0, y0, x1, y1, x2, y2, cfire::gfx::Color{r, g, b, a});
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    cfire::gfx::assign_clip(cmd, active_clip_locked(st));
    push_cmd_locked(st, cmd);
}

void cfire_surface_metrics_out(
    float* out_width_pt, float* out_height_pt, float* out_scale,
    float* out_safe_top, float* out_safe_bottom, float* out_safe_left, float* out_safe_right,
    bool* out_dark_mode, bool* out_low_power_mode
) {
    auto m = cfire_surface_metrics_get();
    if (out_width_pt) *out_width_pt = m.width_pt;
    if (out_height_pt) *out_height_pt = m.height_pt;
    if (out_scale) *out_scale = m.scale;
    if (out_safe_top) *out_safe_top = m.safe_top;
    if (out_safe_bottom) *out_safe_bottom = m.safe_bottom;
    if (out_safe_left) *out_safe_left = m.safe_left;
    if (out_safe_right) *out_safe_right = m.safe_right;
    if (out_dark_mode) *out_dark_mode = m.dark_mode;
    if (out_low_power_mode) *out_low_power_mode = m.low_power_mode;
}

void cfire_surface_pop_input_out(
    int32_t* out_kind,
    float* out_x, float* out_y, float* out_dx, float* out_dy,
    int32_t* out_key_code,
    int64_t* out_timestamp_us
) {
    auto ev = cfire_surface_pop_input();
    if (out_kind) *out_kind = ev.kind;
    if (out_x) *out_x = ev.x;
    if (out_y) *out_y = ev.y;
    if (out_dx) *out_dx = ev.dx;
    if (out_dy) *out_dy = ev.dy;
    if (out_key_code) *out_key_code = ev.key_code;
    if (out_timestamp_us) *out_timestamp_us = ev.timestamp_us;
}

void cfire_surface_measure_text_out(
    cfire_str_view text,
    float size_pt,
    int32_t font_id,
    float* out_width,
    float* out_height,
    float* out_ascent,
    float* out_descent
) {
    auto m = cfire_surface_measure_text(text, size_pt, font_id);
    if (out_width) *out_width = m.width;
    if (out_height) *out_height = m.height;
    if (out_ascent) *out_ascent = m.ascent;
    if (out_descent) *out_descent = m.descent;
}

void cfire_surface_wrap_text_packed(
    cfire_str_view text,
    float max_width,
    float size_pt,
    int32_t font_id,
    cfire_owned_bytes* out_packed
) {
    if (!out_packed) return;
    *out_packed = cfire_owned_bytes{};
    auto& st = state();
    std::vector<std::string> wrapped;
    {
        std::lock_guard<std::mutex> lk(st.mtx);
        wrapped = st.atlas.wrap_text(cfire::abi::to_sv(text), max_width, size_pt, font_id);
    }
    std::vector<std::uint8_t> buf;
    auto push_u32 = [&](std::uint32_t v) {
        buf.push_back(static_cast<std::uint8_t>(v & 0xFFu));
        buf.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFFu));
        buf.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFFu));
        buf.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFFu));
    };
    push_u32(static_cast<std::uint32_t>(wrapped.size()));
    for (const auto& s : wrapped) {
        push_u32(static_cast<std::uint32_t>(s.size()));
        const auto* p = reinterpret_cast<const std::uint8_t*>(s.data());
        buf.insert(buf.end(), p, p + s.size());
    }
    *out_packed = cfire_owned_bytes_copy(buf.data(), buf.size());
}

void cfire_surface_set_custom_cpu_fallback_scalars(
    int32_t effect_id,
    cfire_surface_custom_eval_scalars_fn fn,
    void* ctx,
    cfire_drop_fn drop
) {
    if (effect_id <= 0 || !fn) {
        if (drop && ctx) drop(ctx);
        return;
    }
    std::shared_ptr<void> shared_ctx(ctx, [drop](void* p) {
        if (drop && p) drop(p);
    });
    auto& st = state();
    std::lock_guard<std::mutex> lk(st.mtx);
    st.custom_cpu_fallbacks[effect_id] = [fn, shared_ctx = std::move(shared_ctx)](
        std::uint32_t,
        float local_x, float local_y,
        float size_w, float size_h,
        const cfire::gfx::DrawCmd& cmd,
        float time_sec,
        float aa
    ) -> cfire::gfx::Color {
        float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;
        fn(
            shared_ctx.get(),
            local_x, local_y, size_w, size_h,
            cmd.fill[0], cmd.fill[1], cmd.fill[2], cmd.fill[3],
            cmd.border[0], cmd.border[1], cmd.border[2], cmd.border[3],
            cmd.geom[0], cmd.geom[1], cmd.geom[2], cmd.geom[3],
            cmd.extra0, cmd.extra1, time_sec, aa,
            &r, &g, &b, &a
        );
        return cfire::gfx::Color{r, g, b, a};
    };
}

} // extern "C"
