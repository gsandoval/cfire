// runtime/src/gfx_raster.cpp — ext:gfx/raster C-ABI Implementation (libcfire_gfx_raster.a)

#include "../abi/cfire_gfx_raster_abi.h"
#include "../abi/cfire_abi_cpp.hpp"
#include "../core/gfx/draw_cmd.hpp"
#include "../core/gfx/font_atlas.hpp"
#include "../core/gfx/icons.hpp"
#include "../core/gfx/sdf_cpu.hpp"
#include "../core/fs.hpp"
#include "../vendor/stb/stb_cfire.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace {

struct SharedRasterFont {
    std::mutex mtx{};
    cfire::gfx::FontAtlas atlas{};
};

auto font_state() -> SharedRasterFont& {
    static SharedRasterFont state{};
    return state;
}

void stbi_vec_write_cb(void* ctx, void* data, int size) {
    if (!ctx || !data || size <= 0) return;
    auto* out = static_cast<std::vector<std::uint8_t>*>(ctx);
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    out->insert(out->end(), bytes, bytes + size);
}

void render_cmds_impl(
    std::uint8_t* pixels_rgba8,
    std::size_t pixels_len,
    std::int32_t width,
    std::int32_t height,
    std::span<const cfire::gfx::DrawCmd> cmds
) {
    if (!pixels_rgba8 || width <= 0 || height <= 0 || cmds.empty()) return;
    const std::size_t need = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u;
    if (pixels_len < need) return;
    static const std::unordered_map<std::uint32_t, cfire::gfx::RgbaTextureView> kEmptyTex{};
    auto& fs = font_state();
    std::lock_guard<std::mutex> lock(fs.mtx);
    cfire::gfx::render_commands_cpu(
        std::span<std::uint8_t>(pixels_rgba8, need), width, height, 1.0f,
        cfire::gfx::Color{0.0f, 0.0f, 0.0f, 0.0f}, false,
        cmds, fs.atlas, kEmptyTex, nullptr, 0.0f
    );
}

auto encode_png_vec(
    const std::uint8_t* pixels_rgba8,
    std::size_t pixels_len,
    std::int32_t width,
    std::int32_t height,
    cfire_error* out_err
) -> std::expected<std::vector<std::uint8_t>, int> {
    if (!pixels_rgba8 || width <= 0 || height <= 0 ||
        pixels_len < static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u) {
        cfire::abi::set_err(out_err, "encode_png: invalid image dimensions or pixel buffer", 1);
        return std::unexpected(1);
    }
    std::vector<std::uint8_t> out;
    int ok = stbi_write_png_to_func(
        stbi_vec_write_cb, &out,
        width, height, 4,
        pixels_rgba8, width * 4
    );
    if (ok == 0 || out.empty()) {
        cfire::abi::set_err(out_err, "encode_png failed", 1);
        return std::unexpected(1);
    }
    return out;
}

auto encode_jpeg_vec(
    const std::uint8_t* pixels_rgba8,
    std::size_t pixels_len,
    std::int32_t width,
    std::int32_t height,
    std::int32_t quality,
    cfire_error* out_err
) -> std::expected<std::vector<std::uint8_t>, int> {
    if (!pixels_rgba8 || width <= 0 || height <= 0 ||
        pixels_len < static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u) {
        cfire::abi::set_err(out_err, "encode_jpeg: invalid image dimensions or pixel buffer", 1);
        return std::unexpected(1);
    }
    std::vector<std::uint8_t> out;
    int ok = stbi_write_jpg_to_func(
        stbi_vec_write_cb, &out,
        width, height, 4,
        pixels_rgba8, std::clamp(quality, 1, 100)
    );
    if (ok == 0 || out.empty()) {
        cfire::abi::set_err(out_err, "encode_jpeg failed", 1);
        return std::unexpected(1);
    }
    return out;
}

auto copy_bytes_to_owned(const std::vector<std::uint8_t>& src) -> cfire_owned_bytes {
    cfire_owned_bytes out{};
    if (!src.empty()) {
        out = cfire_owned_bytes_alloc(src.size());
        if (out.ptr) {
            std::memcpy(out.ptr, src.data(), src.size());
            out.len = src.size();
        }
    }
    return out;
}

} // namespace

extern "C" {

int32_t cfire_raster_font_id(int32_t role) {
    return cfire::gfx::font_role_id(static_cast<cfire::gfx::FontRole>(role));
}

cfire_status_t cfire_raster_load_font(cfire_str_view path, int32_t* out_id, cfire_error* out_err) {
    auto& fs = font_state();
    std::lock_guard<std::mutex> lock(fs.mtx);
    auto res = fs.atlas.load_font(std::filesystem::path(cfire::abi::to_sv(path)));
    if (!res) {
        cfire::abi::set_err(out_err, res.error());
        return res.error().code() != 0 ? res.error().code() : 1;
    }
    if (out_id) *out_id = *res;
    return CFIRE_OK;
}

cfire_status_t cfire_raster_load_font_bytes(cfire_bytes_view data, int32_t* out_id, cfire_error* out_err) {
    auto& fs = font_state();
    std::lock_guard<std::mutex> lock(fs.mtx);
    std::vector<std::uint8_t> buf;
    if (data.ptr && data.len > 0) buf.assign(data.ptr, data.ptr + data.len);
    auto res = fs.atlas.load_font_bytes(std::move(buf));
    if (!res) {
        cfire::abi::set_err(out_err, res.error());
        return res.error().code() != 0 ? res.error().code() : 1;
    }
    if (out_id) *out_id = *res;
    return CFIRE_OK;
}

cfire_status_t cfire_raster_set_font(int32_t role, cfire_str_view path, cfire_error* out_err) {
    auto& fs = font_state();
    std::lock_guard<std::mutex> lock(fs.mtx);
    auto res = fs.atlas.set_role_font(
        static_cast<cfire::gfx::FontRole>(role),
        std::filesystem::path(cfire::abi::to_sv(path)));
    if (!res) {
        cfire::abi::set_err(out_err, res.error());
        return res.error().code() != 0 ? res.error().code() : 1;
    }
    return CFIRE_OK;
}

cfire_status_t cfire_raster_set_font_bytes(int32_t role, cfire_bytes_view data, cfire_error* out_err) {
    auto& fs = font_state();
    std::lock_guard<std::mutex> lock(fs.mtx);
    std::vector<std::uint8_t> buf;
    if (data.ptr && data.len > 0) buf.assign(data.ptr, data.ptr + data.len);
    auto res = fs.atlas.set_role_font_bytes(static_cast<cfire::gfx::FontRole>(role), std::move(buf));
    if (!res) {
        cfire::abi::set_err(out_err, res.error());
        return res.error().code() != 0 ? res.error().code() : 1;
    }
    return CFIRE_OK;
}

cfire_raster_text_metrics cfire_raster_measure_text(cfire_str_view text, float size_pt, int32_t font_id) {
    auto& fs = font_state();
    std::lock_guard<std::mutex> lock(fs.mtx);
    auto m = fs.atlas.measure_text(cfire::abi::to_sv(text), size_pt, font_id);
    return cfire_raster_text_metrics{m.width, m.height, m.ascent, m.descent};
}

void cfire_raster_wrap_text(
    cfire_str_view text,
    float max_width,
    float size_pt,
    int32_t font_id,
    cfire_owned_str** out_lines,
    size_t* out_count
) {
    if (out_lines) *out_lines = nullptr;
    if (out_count) *out_count = 0;
    auto& fs = font_state();
    std::vector<std::string> wrapped;
    {
        std::lock_guard<std::mutex> lock(fs.mtx);
        wrapped = fs.atlas.wrap_text(cfire::abi::to_sv(text), max_width, size_pt, font_id);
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

void cfire_raster_free_wrapped_lines(cfire_owned_str* lines, size_t count) {
    if (!lines) return;
    for (std::size_t i = 0; i < count; ++i) {
        cfire_owned_str_free(&lines[i]);
    }
    cfire_free(lines, count * sizeof(cfire_owned_str), alignof(cfire_owned_str));
}

void cfire_raster_render_cmds(
    uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    const void* cmds,
    size_t cmd_count
) {
    if (!cmds || cmd_count == 0) return;
    const auto* typed = static_cast<const cfire::gfx::DrawCmd*>(cmds);
    render_cmds_impl(pixels_rgba8, pixels_len, width, height, std::span<const cfire::gfx::DrawCmd>(typed, cmd_count));
}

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
) {
    cfire::gfx::Color col{r, g, b, a};
    std::vector<cfire::gfx::DrawCmd> cmds;
    cmds.push_back(cfire::gfx::make_quad_bezier_cmd(x0, y0, cx, cy, x1, y1, thickness, col, dashed));
    if (arrowhead) {
        cfire::gfx::emit_arrowhead(cmds, x1, y1, x1 - cx, y1 - cy, std::max(7.0f, thickness * 3.5f), thickness, col);
    }
    render_cmds_impl(pixels_rgba8, pixels_len, width, height, cmds);
}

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
) {
    std::vector<cfire::gfx::DrawCmd> cmds;
    cfire::gfx::emit_icon(cmds, cx, cy, size_pt, static_cast<cfire::gfx::Icon>(icon_id), thickness, cfire::gfx::Color{r, g, b, a});
    render_cmds_impl(pixels_rgba8, pixels_len, width, height, cmds);
}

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
) {
    auto sv = cfire::abi::to_sv(text);
    if (!pixels_rgba8 || sv.empty() || width <= 0 || height <= 0) return;
    const std::size_t need = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u;
    if (pixels_len < need) return;
    static const std::unordered_map<std::uint32_t, cfire::gfx::RgbaTextureView> kEmptyTex{};
    auto& fs = font_state();
    std::lock_guard<std::mutex> lock(fs.mtx);
    std::vector<cfire::gfx::DrawCmd> cmds;
    fs.atlas.layout_glyphs(
        x, y, size_pt, static_cast<cfire::gfx::Align>(align), font_id, sv,
        cfire::gfx::kUnclippedBounds, cfire::gfx::Color{r, g, b, a}, cmds
    );
    std::vector<std::uint8_t> tmp(pixels_rgba8, pixels_rgba8 + need);
    cfire::gfx::render_commands_cpu(
        tmp, width, height, 1.0f, cfire::gfx::Color{0.0f, 0.0f, 0.0f, 0.0f}, false,
        cmds, fs.atlas, kEmptyTex, nullptr, 0.0f
    );
    std::memcpy(pixels_rgba8, tmp.data(), need);
}

cfire_status_t cfire_raster_encode_png(
    const uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    cfire_owned_bytes* out_bytes,
    cfire_error* out_err
) {
    auto res = encode_png_vec(pixels_rgba8, pixels_len, width, height, out_err);
    if (!res) return res.error();
    if (out_bytes) *out_bytes = copy_bytes_to_owned(*res);
    return CFIRE_OK;
}

cfire_status_t cfire_raster_encode_jpeg(
    const uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    int32_t quality,
    cfire_owned_bytes* out_bytes,
    cfire_error* out_err
) {
    auto res = encode_jpeg_vec(pixels_rgba8, pixels_len, width, height, quality, out_err);
    if (!res) return res.error();
    if (out_bytes) *out_bytes = copy_bytes_to_owned(*res);
    return CFIRE_OK;
}

cfire_status_t cfire_raster_decode_image(
    cfire_bytes_view data,
    int32_t* out_w,
    int32_t* out_h,
    cfire_owned_bytes* out_pixels,
    cfire_error* out_err
) {
    if (!data.ptr || data.len == 0) {
        cfire::abi::set_err(out_err, "decode_image: empty buffer", 1);
        return 1;
    }
    int w = 0, h = 0, comp = 0;
    stbi_uc* raw = stbi_load_from_memory(
        data.ptr, static_cast<int>(data.len), &w, &h, &comp, 4
    );
    if (!raw || w <= 0 || h <= 0) {
        if (raw) stbi_image_free(raw);
        const char* reason = stbi_failure_reason();
        cfire::abi::set_err(out_err, std::format("decode_image failed: {}", reason ? reason : "unknown error"), 1);
        return 1;
    }
    const std::size_t total = static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u;
    if (out_w) *out_w = w;
    if (out_h) *out_h = h;
    if (out_pixels) {
        *out_pixels = cfire_owned_bytes_alloc(total);
        if (out_pixels->ptr) {
            std::memcpy(out_pixels->ptr, raw, total);
            out_pixels->len = total;
        }
    }
    stbi_image_free(raw);
    return CFIRE_OK;
}

cfire_status_t cfire_raster_save_png(
    const uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    cfire_str_view path,
    cfire_error* out_err
) {
    auto bytes = encode_png_vec(pixels_rgba8, pixels_len, width, height, out_err);
    if (!bytes) return bytes.error();
    auto wr = cfire::fs::write_bytes(std::filesystem::path(cfire::abi::to_sv(path)), *bytes);
    if (!wr) {
        cfire::abi::set_err(out_err, wr.error());
        return wr.error().code() != 0 ? wr.error().code() : 1;
    }
    return CFIRE_OK;
}

cfire_status_t cfire_raster_save_jpeg(
    const uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    int32_t quality,
    cfire_str_view path,
    cfire_error* out_err
) {
    auto bytes = encode_jpeg_vec(pixels_rgba8, pixels_len, width, height, quality, out_err);
    if (!bytes) return bytes.error();
    auto wr = cfire::fs::write_bytes(std::filesystem::path(cfire::abi::to_sv(path)), *bytes);
    if (!wr) {
        cfire::abi::set_err(out_err, wr.error());
        return wr.error().code() != 0 ? wr.error().code() : 1;
    }
    return CFIRE_OK;
}

cfire_status_t cfire_raster_load_image(
    cfire_str_view path,
    int32_t* out_w,
    int32_t* out_h,
    cfire_owned_bytes* out_pixels,
    cfire_error* out_err
) {
    auto bytes = cfire::fs::read_bytes(std::filesystem::path(cfire::abi::to_sv(path)));
    if (!bytes) {
        cfire::abi::set_err(out_err, bytes.error());
        return bytes.error().code() != 0 ? bytes.error().code() : 1;
    }
    return cfire_raster_decode_image(
        cfire::abi::bytes_view(*bytes), out_w, out_h, out_pixels, out_err
    );
}

void cfire_raster_draw_rect(
    uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    float x, float y, float w, float h,
    float r, float g, float b, float a
) {
    cfire::gfx::DrawCmd cmd = cfire::gfx::make_rect_cmd(
        x, y, w, h, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
        cfire::gfx::Color{r, g, b, a}, cfire::gfx::Color{0, 0, 0, 0}
    );
    render_cmds_impl(pixels_rgba8, pixels_len, width, height, std::span<const cfire::gfx::DrawCmd>(&cmd, 1));
}

void cfire_raster_draw_rounded_rect(
    uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    float x, float y, float w, float h,
    float radius, float border_w,
    float fr, float fg, float fb, float fa,
    float br, float bg, float bb, float ba
) {
    cfire::gfx::DrawCmd cmd = cfire::gfx::make_rect_cmd(
        x, y, w, h, radius, radius, radius, radius, border_w,
        cfire::gfx::Color{fr, fg, fb, fa}, cfire::gfx::Color{br, bg, bb, ba}
    );
    render_cmds_impl(pixels_rgba8, pixels_len, width, height, std::span<const cfire::gfx::DrawCmd>(&cmd, 1));
}

void cfire_raster_draw_dashed_rect(
    uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    float x, float y, float w, float h,
    float radius, float border_w, float dash_len,
    float fr, float fg, float fb, float fa,
    float br, float bg, float bb, float ba
) {
    cfire::gfx::DrawCmd cmd = cfire::gfx::make_rect_cmd(
        x, y, w, h, radius, radius, radius, radius, border_w,
        cfire::gfx::Color{fr, fg, fb, fa}, cfire::gfx::Color{br, bg, bb, ba},
        cfire::gfx::CMD_FLAG_DASHED, dash_len
    );
    render_cmds_impl(pixels_rgba8, pixels_len, width, height, std::span<const cfire::gfx::DrawCmd>(&cmd, 1));
}

void cfire_raster_draw_circle(
    uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    float cx, float cy, float radius, float border_w,
    float fr, float fg, float fb, float fa,
    float br, float bg, float bb, float ba
) {
    cfire::gfx::DrawCmd cmd = cfire::gfx::make_circle_cmd(
        cx, cy, radius, border_w,
        cfire::gfx::Color{fr, fg, fb, fa}, cfire::gfx::Color{br, bg, bb, ba}
    );
    render_cmds_impl(pixels_rgba8, pixels_len, width, height, std::span<const cfire::gfx::DrawCmd>(&cmd, 1));
}

void cfire_raster_draw_line(
    uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    float x1, float y1, float x2, float y2,
    float thickness,
    float r, float g, float b, float a,
    bool dashed
) {
    cfire::gfx::DrawCmd cmd = cfire::gfx::make_line_cmd(
        x1, y1, x2, y2, thickness, cfire::gfx::Color{r, g, b, a},
        dashed ? cfire::gfx::CMD_FLAG_DASHED : 0u
    );
    render_cmds_impl(pixels_rgba8, pixels_len, width, height, std::span<const cfire::gfx::DrawCmd>(&cmd, 1));
}

void cfire_raster_draw_tri(
    uint8_t* pixels_rgba8,
    size_t pixels_len,
    int32_t width,
    int32_t height,
    float x0, float y0, float x1, float y1, float x2, float y2,
    float r, float g, float b, float a
) {
    cfire::gfx::DrawCmd cmd = cfire::gfx::make_tri_cmd(
        x0, y0, x1, y1, x2, y2, cfire::gfx::Color{r, g, b, a}
    );
    render_cmds_impl(pixels_rgba8, pixels_len, width, height, std::span<const cfire::gfx::DrawCmd>(&cmd, 1));
}

void cfire_raster_measure_text_out(
    cfire_str_view text,
    float size_pt,
    int32_t font_id,
    float* out_width,
    float* out_height,
    float* out_ascent,
    float* out_descent
) {
    auto m = cfire_raster_measure_text(text, size_pt, font_id);
    if (out_width) *out_width = m.width;
    if (out_height) *out_height = m.height;
    if (out_ascent) *out_ascent = m.ascent;
    if (out_descent) *out_descent = m.descent;
}

void cfire_raster_wrap_text_packed(
    cfire_str_view text,
    float max_width,
    float size_pt,
    int32_t font_id,
    cfire_owned_bytes* out_packed
) {
    if (!out_packed) return;
    *out_packed = cfire_owned_bytes{};
    auto& fs = font_state();
    std::vector<std::string> wrapped;
    {
        std::lock_guard<std::mutex> lock(fs.mtx);
        wrapped = fs.atlas.wrap_text(cfire::abi::to_sv(text), max_width, size_pt, font_id);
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
    *out_packed = copy_bytes_to_owned(buf);
}

} // extern "C"
