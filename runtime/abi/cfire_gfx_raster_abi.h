#pragma once
// runtime/abi/cfire_gfx_raster_abi.h — C11/C++23 ABI for ext:gfx/raster (libcfire_gfx_raster.a)

#ifndef CFIRE_GFX_RASTER_ABI_H
#define CFIRE_GFX_RASTER_ABI_H

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cfire_raster_text_metrics {
    float width;
    float height;
    float ascent;
    float descent;
} cfire_raster_text_metrics;

int32_t cfire_raster_font_id(int32_t role);
cfire_status_t cfire_raster_load_font(cfire_str_view path, int32_t* out_id, cfire_error* out_err);
cfire_status_t cfire_raster_load_font_bytes(cfire_bytes_view data, int32_t* out_id, cfire_error* out_err);
cfire_status_t cfire_raster_set_font(int32_t role, cfire_str_view path, cfire_error* out_err);
cfire_status_t cfire_raster_set_font_bytes(int32_t role, cfire_bytes_view data, cfire_error* out_err);

cfire_raster_text_metrics cfire_raster_measure_text(cfire_str_view text, float size_pt, int32_t font_id);
void cfire_raster_wrap_text(
    cfire_str_view text,
    float max_width,
    float size_pt,
    int32_t font_id,
    cfire_owned_str** out_lines,
    size_t* out_count
);
void cfire_raster_free_wrapped_lines(cfire_owned_str* lines, size_t count);

void cfire_raster_render_cmds(
    uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    const void* cmds,
    size_t cmd_count
);
void cfire_raster_draw_arc(
    uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    float x0, float y0, float cx, float cy, float x1, float y1,
    float thickness,
    float r, float g, float b, float a,
    bool dashed,
    bool arrowhead
);
void cfire_raster_draw_icon(
    uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    float cx, float cy,
    float size_pt,
    int32_t icon_id,
    float thickness,
    float r, float g, float b, float a
);
void cfire_raster_draw_text(
    uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    float x, float y,
    float size_pt,
    int32_t align,
    int32_t font_id,
    float r, float g, float b, float a,
    cfire_str_view text
);

cfire_status_t cfire_raster_encode_png(
    const uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    cfire_owned_bytes* out_bytes,
    cfire_error* out_err
);
cfire_status_t cfire_raster_encode_jpeg(
    const uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    int32_t quality,
    cfire_owned_bytes* out_bytes,
    cfire_error* out_err
);
cfire_status_t cfire_raster_decode_image(
    cfire_bytes_view data,
    int32_t* out_w,
    int32_t* out_h,
    cfire_owned_bytes* out_pixels,
    cfire_error* out_err
);
cfire_status_t cfire_raster_save_png(
    const uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    cfire_str_view path,
    cfire_error* out_err
);
cfire_status_t cfire_raster_save_jpeg(
    const uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    int32_t quality,
    cfire_str_view path,
    cfire_error* out_err
);
cfire_status_t cfire_raster_load_image(
    cfire_str_view path,
    int32_t* out_w,
    int32_t* out_h,
    cfire_owned_bytes* out_pixels,
    cfire_error* out_err
);

void cfire_raster_draw_rect(
    uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    float x, float y, float w, float h,
    float r, float g, float b, float a
);
void cfire_raster_draw_rounded_rect(
    uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    float x, float y, float w, float h,
    float radius, float border_w,
    float fr, float fg, float fb, float fa,
    float br, float bg, float bb, float ba
);
void cfire_raster_draw_dashed_rect(
    uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    float x, float y, float w, float h,
    float radius, float border_w, float dash_len,
    float fr, float fg, float fb, float fa,
    float br, float bg, float bb, float ba
);
void cfire_raster_draw_circle(
    uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    float cx, float cy, float radius, float border_w,
    float fr, float fg, float fb, float fa,
    float br, float bg, float bb, float ba
);
void cfire_raster_draw_line(
    uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    float x1, float y1, float x2, float y2,
    float thickness,
    float r, float g, float b, float a,
    bool dashed
);
void cfire_raster_draw_tri(
    uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    float x0, float y0, float x1, float y1, float x2, float y2,
    float r, float g, float b, float a
);
void cfire_raster_measure_text_out(
    cfire_str_view text,
    float size_pt,
    int32_t font_id,
    float* out_width,
    float* out_height,
    float* out_ascent,
    float* out_descent
);
void cfire_raster_wrap_text_packed(
    cfire_str_view text,
    float max_width,
    float size_pt,
    int32_t font_id,
    cfire_owned_bytes* out_packed
);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_GFX_RASTER_ABI_H
