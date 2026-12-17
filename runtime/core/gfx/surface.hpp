#pragma once
// cfire Standard Library — Immediate-Mode Native GPU 2D SDF Surface (`ext:gfx/surface`)

#include "draw_cmd.hpp"
#include "raster.hpp"
#include "../../abi/cfire_gfx_surface_abi.h"
#include "../../abi/cfire_abi_cpp.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cfire::surface {

using Color = cfire::gfx::Color;
using Align = cfire::gfx::Align;
using Icon = cfire::gfx::Icon;
using FontRole = cfire::gfx::FontRole;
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

// ============================================================================
// Capabilities, Pacing & Metrics
// ============================================================================

[[nodiscard]] inline auto is_windowed_supported() noexcept -> bool {
    return cfire_surface_is_windowed_supported();
}

[[nodiscard]] inline auto is_low_power_mode() noexcept -> bool {
    return cfire_surface_is_low_power_mode();
}

inline void set_frame_mode(FrameMode mode) noexcept {
    cfire_surface_set_frame_mode(static_cast<std::int32_t>(mode));
}

inline void request_redraw() noexcept {
    cfire_surface_request_redraw();
}

inline void request_active_frames(std::int32_t frames) noexcept {
    cfire_surface_request_active_frames(frames);
}

inline void request_ambient_fps(std::int32_t fps = 30) noexcept {
    cfire_surface_request_ambient_fps(fps);
}

[[nodiscard]] inline auto metrics() noexcept -> Metrics {
    auto m = cfire_surface_metrics_get();
    return Metrics{
        m.width_pt, m.height_pt, m.scale,
        m.safe_top, m.safe_bottom, m.safe_left, m.safe_right,
        m.dark_mode, m.low_power_mode
    };
}

[[nodiscard]] inline auto pop_input() noexcept -> InputEvent {
    auto ev = cfire_surface_pop_input();
    return InputEvent{
        static_cast<TouchKind>(ev.kind), ev.x, ev.y, ev.dx, ev.dy, ev.key_code, ev.timestamp_us
    };
}

inline void inject_touch(
    TouchKind kind,
    float x, float y,
    float dx = 0.0f, float dy = 0.0f,
    std::int32_t key_code = 0
) noexcept {
    cfire_surface_inject_touch(static_cast<std::int32_t>(kind), x, y, dx, dy, key_code);
}

// ============================================================================
// Frame Recording & Immediate-Mode Drawing Commands
// ============================================================================

inline void begin_frame(Color clear_color = Color{0.0f, 0.0f, 0.0f, 1.0f}) {
    cfire_surface_begin_frame(clear_color.r, clear_color.g, clear_color.b, clear_color.a);
}

inline void push_clip(const Rect& rc) {
    cfire_surface_push_clip(rc.x, rc.y, rc.w, rc.h);
}

inline void pop_clip() {
    cfire_surface_pop_clip();
}

inline void push_rect(const Rect& rc, float radius, float border_w, Color fill, Color border) {
    auto cmd = cfire::gfx::make_rect_cmd(
        rc.x, rc.y, rc.w, rc.h, radius, radius, radius, radius, border_w, fill, border
    );
    cfire_surface_push_cmd(&cmd);
}

inline void push_rounded_rect(
    const Rect& rc, float r_tl, float r_tr, float r_br, float r_bl,
    float border_w, Color fill, Color border
) {
    auto cmd = cfire::gfx::make_rect_cmd(
        rc.x, rc.y, rc.w, rc.h, r_tl, r_tr, r_br, r_bl, border_w, fill, border
    );
    cfire_surface_push_cmd(&cmd);
}

inline void push_dashed_rect(const Rect& rc, float radius, float border_w, float dash_len, Color fill, Color border) {
    auto cmd = cfire::gfx::make_rect_cmd(
        rc.x, rc.y, rc.w, rc.h, radius, radius, radius, radius,
        border_w, fill, border, cfire::gfx::CMD_FLAG_DASHED, dash_len
    );
    cfire_surface_push_cmd(&cmd);
}

inline void push_glow_rect(const Rect& rc, float radius, float spread, Color col) {
    auto cmd = cfire::gfx::make_rect_cmd(
        rc.x, rc.y, rc.w, rc.h, radius, radius, radius, radius,
        0.0f, col, Color{0, 0, 0, 0}, cfire::gfx::CMD_FLAG_GLOW, spread
    );
    cfire_surface_push_cmd(&cmd);
}

inline void push_circle(float cx, float cy, float radius, float border_w, Color fill, Color border) {
    auto cmd = cfire::gfx::make_circle_cmd(cx, cy, radius, border_w, fill, border);
    cfire_surface_push_cmd(&cmd);
}

inline void push_dashed_circle(
    float cx, float cy, float radius, float border_w, float dash_count, float rot_rad, Color fill, Color border
) {
    auto cmd = cfire::gfx::make_circle_cmd(
        cx, cy, radius, border_w, fill, border, cfire::gfx::CMD_FLAG_DASHED, dash_count, rot_rad
    );
    cfire_surface_push_cmd(&cmd);
}

inline void push_line(float x1, float y1, float x2, float y2, float thickness, Color col, bool dashed = false) {
    auto cmd = cfire::gfx::make_line_cmd(
        x1, y1, x2, y2, thickness, col, dashed ? cfire::gfx::CMD_FLAG_DASHED : 0u
    );
    cfire_surface_push_cmd(&cmd);
}

inline void push_glow_line(
    float x1, float y1, float x2, float y2,
    float core_w, float bloom_r, std::int32_t cadence, bool casing, Color col
) {
    std::uint32_t flags = cfire::gfx::CMD_FLAG_GLOW;
    if (casing) flags |= cfire::gfx::CMD_FLAG_CASING;
    const std::uint32_t cad = static_cast<std::uint32_t>(std::clamp<std::int32_t>(cadence, 0, 15));
    flags |= (cad << cfire::gfx::CMD_CADENCE_SHIFT);
    auto cmd = cfire::gfx::make_line_cmd(x1, y1, x2, y2, core_w, col, flags, bloom_r);
    cfire_surface_push_cmd(&cmd);
}

inline void push_tri(float x0, float y0, float x1, float y1, float x2, float y2, Color col) {
    auto cmd = cfire::gfx::make_tri_cmd(x0, y0, x1, y1, x2, y2, col);
    cfire_surface_push_cmd(&cmd);
}

inline void push_arc(
    float x0, float y0, float cx, float cy, float x1, float y1,
    float thickness, Color col, bool dashed = false, bool arrowhead = false
) {
    cfire_surface_push_arc(x0, y0, cx, cy, x1, y1, thickness, col.r, col.g, col.b, col.a, dashed, arrowhead);
}

inline void push_icon(float cx, float cy, float size_pt, Icon icon, float thickness, Color col) {
    cfire_surface_push_icon(cx, cy, size_pt, static_cast<std::int32_t>(icon), thickness, col.r, col.g, col.b, col.a);
}

inline void push_grid(const Rect& rc, float step_pt, float thickness, Color col) {
    cfire_surface_push_grid(rc.x, rc.y, rc.w, rc.h, step_pt, thickness, col.r, col.g, col.b, col.a);
}

inline void push_hatch_rect(
    const Rect& rc, float radius, float border_w, float spacing_pt,
    Color fill, Color hatch, Color border
) {
    cfire_surface_push_hatch_rect(
        rc.x, rc.y, rc.w, rc.h, radius, border_w, spacing_pt,
        fill.r, fill.g, fill.b, fill.a,
        hatch.r, hatch.g, hatch.b, hatch.a,
        border.r, border.g, border.b, border.a
    );
}

inline void push_scanlines(const Rect& rc, float spacing_pt, Color col) {
    cfire_surface_push_scanlines(rc.x, rc.y, rc.w, rc.h, spacing_pt, col.r, col.g, col.b, col.a);
}

inline void push_text(
    float x, float y, float size_pt, Align align, std::int32_t font_id, Color col, std::string_view text
) {
    cfire_surface_push_text(
        x, y, size_pt, static_cast<std::int32_t>(align), font_id,
        col.r, col.g, col.b, col.a, cfire::abi::view(text)
    );
}

[[nodiscard]] inline auto font_id(FontRole role) noexcept -> std::int32_t {
    return cfire_surface_font_id(static_cast<std::int32_t>(role));
}

[[nodiscard]] inline auto load_font(std::string_view path) -> std::expected<std::int32_t, cfire::Error> {
    std::int32_t id = 0;
    cfire_error err{};
    if (cfire_surface_load_font(cfire::abi::view(path), &id, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return id;
}

[[nodiscard]] inline auto load_font_bytes(std::span<const std::uint8_t> data)
    -> std::expected<std::int32_t, cfire::Error>
{
    std::int32_t id = 0;
    cfire_error err{};
    if (cfire_surface_load_font_bytes(cfire::abi::bytes_view(data), &id, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return id;
}

[[nodiscard]] inline auto set_font(FontRole role, std::string_view path)
    -> std::expected<void, cfire::Error>
{
    cfire_error err{};
    if (cfire_surface_set_font(static_cast<std::int32_t>(role), cfire::abi::view(path), &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return {};
}

[[nodiscard]] inline auto set_font_bytes(FontRole role, std::span<const std::uint8_t> data)
    -> std::expected<void, cfire::Error>
{
    cfire_error err{};
    if (cfire_surface_set_font_bytes(static_cast<std::int32_t>(role), cfire::abi::bytes_view(data), &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return {};
}

[[nodiscard]] inline auto measure_text(std::string_view text, float size_pt, std::int32_t font_id = 0) -> TextMetrics {
    auto m = cfire_surface_measure_text(cfire::abi::view(text), size_pt, font_id);
    return TextMetrics{m.width, m.height, m.ascent, m.descent};
}

[[nodiscard]] inline auto wrap_text(
    std::string_view text, float max_width, float size_pt, std::int32_t font_id = 0
) -> std::vector<std::string> {
    cfire_owned_str* lines = nullptr;
    std::size_t count = 0;
    cfire_surface_wrap_text(cfire::abi::view(text), max_width, size_pt, font_id, &lines, &count);
    std::vector<std::string> out;
    if (lines && count > 0) {
        out.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            out.emplace_back(cfire::abi::to_sv(lines[i]));
        }
        cfire_surface_free_wrapped_lines(lines, count);
    }
    return out;
}

[[nodiscard]] inline auto upload_texture(const cfire::raster::Image& img) -> std::expected<std::int32_t, cfire::Error> {
    std::int32_t slot = 0;
    cfire_error err{};
    if (cfire_surface_upload_texture(img.width, img.height, img.pixels.data(), img.pixels.size(), &slot, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return slot;
}

inline void free_texture(std::int32_t slot) noexcept {
    cfire_surface_free_texture(slot);
}

inline void push_texture(
    std::int32_t slot,
    const Rect& dst,
    Color tint = Color{1.0f, 1.0f, 1.0f, 1.0f},
    float corner_radius = 0.0f
) {
    cfire_surface_push_texture(slot, dst.x, dst.y, dst.w, dst.h, tint.r, tint.g, tint.b, tint.a, corner_radius);
}

[[nodiscard]] inline auto register_custom_effect(
    std::string_view name,
    std::string_view metal_fn_src,
    std::string_view glsl_fn_src = ""
) -> std::expected<std::int32_t, cfire::Error> {
    std::int32_t eff_id = 0;
    cfire_error err{};
    if (cfire_surface_register_custom_effect(
            cfire::abi::view(name), cfire::abi::view(metal_fn_src), cfire::abi::view(glsl_fn_src), &eff_id, &err
        ) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return eff_id;
}

template <typename EvalFn>
inline void set_custom_cpu_fallback(std::int32_t effect_id, EvalFn cb) {
    if (effect_id <= 0) return;
    struct Holder {
        std::decay_t<EvalFn> fn;
    };
    auto* holder = new Holder{std::move(cb)};
    auto eval_trampoline = +[](
        void* ctx,
        const cfire_surface_custom_eval_ctx* ec,
        float* out_r, float* out_g, float* out_b, float* out_a
    ) {
        if (!ctx || !ec) return;
        CustomEvalCtx cpp_ctx{};
        cpp_ctx.local_x = ec->local_x;
        cpp_ctx.local_y = ec->local_y;
        cpp_ctx.size_w = ec->size_w;
        cpp_ctx.size_h = ec->size_h;
        cpp_ctx.fill = Color{ec->fill_r, ec->fill_g, ec->fill_b, ec->fill_a};
        cpp_ctx.border = Color{ec->border_r, ec->border_g, ec->border_b, ec->border_a};
        cpp_ctx.p0_x = ec->p0_x;
        cpp_ctx.p0_y = ec->p0_y;
        cpp_ctx.p0_z = ec->p0_z;
        cpp_ctx.p0_w = ec->p0_w;
        cpp_ctx.p1_x = ec->p1_x;
        cpp_ctx.p1_y = ec->p1_y;
        cpp_ctx.time_sec = ec->time_sec;
        cpp_ctx.aa = ec->aa;
        Color res = static_cast<Holder*>(ctx)->fn(cpp_ctx);
        if (out_r) *out_r = res.r;
        if (out_g) *out_g = res.g;
        if (out_b) *out_b = res.b;
        if (out_a) *out_a = res.a;
    };
    auto drop_trampoline = +[](void* ctx) {
        delete static_cast<Holder*>(ctx);
    };
    cfire_surface_set_custom_cpu_fallback(effect_id, eval_trampoline, holder, drop_trampoline);
}

[[nodiscard]] inline auto has_gpu_offscreen() noexcept -> bool {
    return cfire_surface_has_gpu_offscreen();
}

inline void push_custom(
    std::int32_t effect_id,
    const Rect& rc,
    Color col,
    Color border_col,
    float p0_x = 0.0f, float p0_y = 0.0f, float p0_z = 0.0f, float p0_w = 0.0f,
    float p1_x = 0.0f, float p1_y = 0.0f
) {
    cfire_surface_push_custom(
        effect_id, rc.x, rc.y, rc.w, rc.h,
        col.r, col.g, col.b, col.a,
        border_col.r, border_col.g, border_col.b, border_col.a,
        p0_x, p0_y, p0_z, p0_w, p1_x, p1_y
    );
}

// ============================================================================
// Headless / Offscreen Rendering & Runloop Entry
// ============================================================================

inline void init_headless(float width_pt = 430.0f, float height_pt = 932.0f, float scale = 2.0f) noexcept {
    cfire_surface_init_headless(width_pt, height_pt, scale);
}

inline void set_headless_metrics(float width_pt, float height_pt, float scale = 2.0f) noexcept {
    cfire_surface_set_headless_metrics(width_pt, height_pt, scale);
}

inline void advance_headless_time(float dt_sec) noexcept {
    cfire_surface_advance_headless_time(dt_sec);
}

[[nodiscard]] inline auto headless_cmd_count() noexcept -> std::int32_t {
    return cfire_surface_headless_cmd_count();
}

[[nodiscard]] inline auto render_offscreen(bool prefer_gpu = true)
    -> std::expected<cfire::raster::Image, cfire::Error>
{
    cfire::raster::Image img{};
    cfire_owned_bytes px{};
    cfire_error err{};
    if (cfire_surface_render_offscreen(prefer_gpu, &img.width, &img.height, &px, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    img.pixels = cfire::abi::take_bytes(px);
    return img;
}

inline void shutdown_headless() noexcept {
    cfire_surface_shutdown_headless();
}

template <typename FrameFn, typename LifecycleFn>
[[nodiscard]] inline auto run(
    std::string_view title,
    std::int32_t width,
    std::int32_t height,
    FrameFn&& on_frame,
    LifecycleFn&& on_lifecycle
) -> std::expected<void, cfire::Error> {
    struct FrameHolder {
        std::decay_t<FrameFn> fn;
    };
    struct LifeHolder {
        std::decay_t<LifecycleFn> fn;
    };
    auto* fh = new FrameHolder{std::forward<FrameFn>(on_frame)};
    auto* lh = new LifeHolder{std::forward<LifecycleFn>(on_lifecycle)};
    auto frame_cb = +[](void* ctx, float dt) {
        if (ctx) static_cast<FrameHolder*>(ctx)->fn(dt);
    };
    auto frame_drop = +[](void* ctx) {
        delete static_cast<FrameHolder*>(ctx);
    };
    auto life_cb = +[](void* ctx, bool active) {
        if (ctx) static_cast<LifeHolder*>(ctx)->fn(active);
    };
    auto life_drop = +[](void* ctx) {
        delete static_cast<LifeHolder*>(ctx);
    };
    cfire_error err{};
    if (cfire_surface_run(
            cfire::abi::view(title), width, height,
            frame_cb, fh, frame_drop,
            life_cb, lh, life_drop,
            &err
        ) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return {};
}

} // namespace cfire::surface
