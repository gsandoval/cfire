#pragma once
// runtime/abi/cfire_gfx_surface_abi.h — C11/C++23 ABI for ext:gfx/surface (libcfire_gfx_surface.a)

#ifndef CFIRE_GFX_SURFACE_ABI_H
#define CFIRE_GFX_SURFACE_ABI_H

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cfire_surface_metrics {
    float width_pt;
    float height_pt;
    float scale;
    float safe_top;
    float safe_bottom;
    float safe_left;
    float safe_right;
    bool  dark_mode;
    bool  low_power_mode;
} cfire_surface_metrics;

typedef struct cfire_surface_input_event {
    int32_t kind;
    float   x;
    float   y;
    float   dx;
    float   dy;
    int32_t key_code;
    int64_t timestamp_us;
} cfire_surface_input_event;

typedef struct cfire_surface_text_metrics {
    float width;
    float height;
    float ascent;
    float descent;
} cfire_surface_text_metrics;

typedef struct cfire_surface_custom_eval_ctx {
    float local_x;
    float local_y;
    float size_w;
    float size_h;
    float fill_r;
    float fill_g;
    float fill_b;
    float fill_a;
    float border_r;
    float border_g;
    float border_b;
    float border_a;
    float p0_x;
    float p0_y;
    float p0_z;
    float p0_w;
    float p1_x;
    float p1_y;
    float time_sec;
    float aa;
} cfire_surface_custom_eval_ctx;

typedef void (*cfire_surface_custom_eval_fn)(
    void* ctx,
    const cfire_surface_custom_eval_ctx* eval_ctx,
    float* out_r,
    float* out_g,
    float* out_b,
    float* out_a
);
typedef void (*cfire_surface_frame_fn)(void* ctx, float dt_sec);
typedef void (*cfire_surface_lifecycle_fn)(void* ctx, bool active);

// Capabilities, pacing & metrics
bool cfire_surface_is_windowed_supported(void);
bool cfire_surface_is_low_power_mode(void);
void cfire_surface_set_frame_mode(int32_t mode);
void cfire_surface_request_redraw(void);
void cfire_surface_request_active_frames(int32_t frames);
void cfire_surface_request_ambient_fps(int32_t fps);
cfire_surface_metrics cfire_surface_metrics_get(void);
cfire_surface_input_event cfire_surface_pop_input(void);
void cfire_surface_inject_touch(
    int32_t kind,
    float x, float y,
    float dx, float dy,
    int32_t key_code
);

// Frame recording & drawing commands
void cfire_surface_begin_frame(float cr, float cg, float cb, float ca);
void cfire_surface_push_clip(float x, float y, float w, float h);
void cfire_surface_pop_clip(void);
void cfire_surface_push_cmd(const void* draw_cmd_96b);
void cfire_surface_push_arc(
    float x0, float y0, float cx, float cy, float x1, float y1,
    float thickness,
    float r, float g, float b, float a,
    bool dashed,
    bool arrowhead
);
void cfire_surface_push_icon(
    float cx, float cy, float size_pt, int32_t icon_id, float thickness,
    float r, float g, float b, float a
);
void cfire_surface_push_grid(
    float x, float y, float w, float h, float step_pt, float thickness,
    float r, float g, float b, float a
);
void cfire_surface_push_hatch_rect(
    float x, float y, float w, float h,
    float radius, float border_w, float spacing_pt,
    float fr, float fg, float fb, float fa,
    float hr, float hg, float hb, float ha,
    float br, float bg, float bb, float ba
);
void cfire_surface_push_scanlines(
    float x, float y, float w, float h, float spacing_pt,
    float r, float g, float b, float a
);
void cfire_surface_push_text(
    float x, float y, float size_pt, int32_t align, int32_t font_id,
    float r, float g, float b, float a,
    cfire_str_view text
);

// Fonts
int32_t cfire_surface_font_id(int32_t role);
cfire_status_t cfire_surface_load_font(cfire_str_view path, int32_t* out_id, cfire_error* out_err);
cfire_status_t cfire_surface_load_font_bytes(cfire_bytes_view data, int32_t* out_id, cfire_error* out_err);
cfire_status_t cfire_surface_set_font(int32_t role, cfire_str_view path, cfire_error* out_err);
cfire_status_t cfire_surface_set_font_bytes(int32_t role, cfire_bytes_view data, cfire_error* out_err);
cfire_surface_text_metrics cfire_surface_measure_text(cfire_str_view text, float size_pt, int32_t font_id);
void cfire_surface_wrap_text(
    cfire_str_view text,
    float max_width,
    float size_pt,
    int32_t font_id,
    cfire_owned_str** out_lines,
    size_t* out_count
);
void cfire_surface_free_wrapped_lines(cfire_owned_str* lines, size_t count);

// Textures
cfire_status_t cfire_surface_upload_texture(
    int32_t width,
    int32_t height,
    const uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t* out_slot,
    cfire_error* out_err
);
void cfire_surface_free_texture(int32_t slot);
void cfire_surface_push_texture(
    int32_t slot,
    float x, float y, float w, float h,
    float tr, float tg, float tb, float ta,
    float corner_radius
);

// Custom effects
cfire_status_t cfire_surface_register_custom_effect(
    cfire_str_view name,
    cfire_str_view metal_fn_src,
    cfire_str_view glsl_fn_src,
    int32_t* out_id,
    cfire_error* out_err
);
void cfire_surface_set_custom_cpu_fallback(
    int32_t effect_id,
    cfire_surface_custom_eval_fn fn,
    void* ctx,
    cfire_drop_fn drop
);
bool cfire_surface_has_gpu_offscreen(void);
void cfire_surface_push_custom(
    int32_t effect_id,
    float x, float y, float w, float h,
    float fr, float fg, float fb, float fa,
    float br, float bg, float bb, float ba,
    float p0_x, float p0_y, float p0_z, float p0_w,
    float p1_x, float p1_y
);

// Headless / Offscreen & Runloop
void cfire_surface_init_headless(float width_pt, float height_pt, float scale);
void cfire_surface_set_headless_metrics(float width_pt, float height_pt, float scale);
void cfire_surface_advance_headless_time(float dt_sec);
int32_t cfire_surface_headless_cmd_count(void);
cfire_status_t cfire_surface_render_offscreen(
    bool prefer_gpu,
    int32_t* out_w,
    int32_t* out_h,
    cfire_owned_bytes* out_pixels,
    cfire_error* out_err
);
void cfire_surface_shutdown_headless(void);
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
);

typedef void (*cfire_surface_custom_eval_scalars_fn)(
    void* ctx,
    float local_x, float local_y, float size_w, float size_h,
    float fill_r, float fill_g, float fill_b, float fill_a,
    float border_r, float border_g, float border_b, float border_a,
    float p0_x, float p0_y, float p0_z, float p0_w,
    float p1_x, float p1_y, float time_sec, float aa,
    float* out_r, float* out_g, float* out_b, float* out_a
);

void cfire_surface_push_rect(
    float x, float y, float w, float h,
    float radius, float border_w,
    float fr, float fg, float fb, float fa,
    float br, float bg, float bb, float ba
);
void cfire_surface_push_rounded_rect(
    float x, float y, float w, float h,
    float r_tl, float r_tr, float r_br, float r_bl, float border_w,
    float fr, float fg, float fb, float fa,
    float br, float bg, float bb, float ba
);
void cfire_surface_push_dashed_rect(
    float x, float y, float w, float h,
    float radius, float border_w, float dash_len,
    float fr, float fg, float fb, float fa,
    float br, float bg, float bb, float ba
);
void cfire_surface_push_glow_rect(
    float x, float y, float w, float h,
    float radius, float spread,
    float r, float g, float b, float a
);
void cfire_surface_push_circle(
    float cx, float cy, float radius, float border_w,
    float fr, float fg, float fb, float fa,
    float br, float bg, float bb, float ba
);
void cfire_surface_push_dashed_circle(
    float cx, float cy, float radius, float border_w,
    float dash_count, float rot_rad,
    float fr, float fg, float fb, float fa,
    float br, float bg, float bb, float ba
);
void cfire_surface_push_line(
    float x1, float y1, float x2, float y2,
    float thickness,
    float r, float g, float b, float a,
    bool dashed
);
void cfire_surface_push_glow_line(
    float x1, float y1, float x2, float y2,
    float core_w, float bloom_r, int32_t cadence, bool casing,
    float r, float g, float b, float a
);
void cfire_surface_push_tri(
    float x0, float y0, float x1, float y1, float x2, float y2,
    float r, float g, float b, float a
);
void cfire_surface_metrics_out(
    float* out_width_pt, float* out_height_pt, float* out_scale,
    float* out_safe_top, float* out_safe_bottom, float* out_safe_left, float* out_safe_right,
    bool* out_dark_mode, bool* out_low_power_mode
);
void cfire_surface_pop_input_out(
    int32_t* out_kind,
    float* out_x, float* out_y, float* out_dx, float* out_dy,
    int32_t* out_key_code,
    int64_t* out_timestamp_us
);
void cfire_surface_measure_text_out(
    cfire_str_view text,
    float size_pt,
    int32_t font_id,
    float* out_width,
    float* out_height,
    float* out_ascent,
    float* out_descent
);
void cfire_surface_wrap_text_packed(
    cfire_str_view text,
    float max_width,
    float size_pt,
    int32_t font_id,
    cfire_owned_bytes* out_packed
);
void cfire_surface_set_custom_cpu_fallback_scalars(
    int32_t effect_id,
    cfire_surface_custom_eval_scalars_fn fn,
    void* ctx,
    cfire_drop_fn drop
);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_GFX_SURFACE_ABI_H
