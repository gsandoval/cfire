#pragma once
// cfire Standard Library — CPU 2D SDF Drawing, Typography & Image Codecs (`ext:gfx/raster`)

#include "draw_cmd.hpp"
#include "../../abi/cfire_gfx_raster_abi.h"
#include "../../abi/cfire_abi_cpp.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cfire::raster {

using Color = cfire::gfx::Color;
using Align = cfire::gfx::Align;
using Icon = cfire::gfx::Icon;
using FontRole = cfire::gfx::FontRole;
using TextMetrics = cfire::gfx::TextMetrics;

using cfire::gfx::from_hex;
using cfire::gfx::rgb;
using cfire::gfx::rgba;

namespace detail {

[[nodiscard]] inline auto over_straight(Color dst, Color src) noexcept -> Color {
    if (src.a <= 0.0005f) return dst;
    float out_a = src.a + dst.a * (1.0f - src.a);
    if (out_a <= 1e-5f) return Color{0.0f, 0.0f, 0.0f, 0.0f};
    float inv_a = 1.0f / out_a;
    float da = dst.a * (1.0f - src.a);
    return Color{
        (src.r * src.a + dst.r * da) * inv_a,
        (src.g * src.a + dst.g * da) * inv_a,
        (src.b * src.a + dst.b * da) * inv_a,
        out_a
    };
}

} // namespace detail

struct Image {
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::vector<std::uint8_t> pixels{};

    void clear(Color col) noexcept {
        if (width <= 0 || height <= 0) return;
        const std::size_t need = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u;
        if (pixels.size() != need) pixels.resize(need);
        const auto r = static_cast<std::uint8_t>(std::clamp(col.r, 0.0f, 1.0f) * 255.0f + 0.5f);
        const auto g = static_cast<std::uint8_t>(std::clamp(col.g, 0.0f, 1.0f) * 255.0f + 0.5f);
        const auto b = static_cast<std::uint8_t>(std::clamp(col.b, 0.0f, 1.0f) * 255.0f + 0.5f);
        const auto a = static_cast<std::uint8_t>(std::clamp(col.a, 0.0f, 1.0f) * 255.0f + 0.5f);
        for (std::size_t i = 0; i < need; i += 4) {
            pixels[i + 0] = r;
            pixels[i + 1] = g;
            pixels[i + 2] = b;
            pixels[i + 3] = a;
        }
    }

    void set_pixel(std::int32_t x, std::int32_t y, Color col) noexcept {
        if (x < 0 || y < 0 || x >= width || y >= height) return;
        const std::size_t off = static_cast<std::size_t>((y * width + x) * 4);
        if (off + 3 >= pixels.size()) return;
        pixels[off + 0] = static_cast<std::uint8_t>(std::clamp(col.r, 0.0f, 1.0f) * 255.0f + 0.5f);
        pixels[off + 1] = static_cast<std::uint8_t>(std::clamp(col.g, 0.0f, 1.0f) * 255.0f + 0.5f);
        pixels[off + 2] = static_cast<std::uint8_t>(std::clamp(col.b, 0.0f, 1.0f) * 255.0f + 0.5f);
        pixels[off + 3] = static_cast<std::uint8_t>(std::clamp(col.a, 0.0f, 1.0f) * 255.0f + 0.5f);
    }

    [[nodiscard]] auto get_pixel(std::int32_t x, std::int32_t y) const noexcept -> Color {
        if (x < 0 || y < 0 || x >= width || y >= height) return Color{0, 0, 0, 0};
        const std::size_t off = static_cast<std::size_t>((y * width + x) * 4);
        if (off + 3 >= pixels.size()) return Color{0, 0, 0, 0};
        return Color{
            static_cast<float>(pixels[off + 0]) / 255.0f,
            static_cast<float>(pixels[off + 1]) / 255.0f,
            static_cast<float>(pixels[off + 2]) / 255.0f,
            static_cast<float>(pixels[off + 3]) / 255.0f
        };
    }

    void blit(const Image& src, std::int32_t dst_x, std::int32_t dst_y) noexcept {
        if (width <= 0 || height <= 0 || src.width <= 0 || src.height <= 0) return;
        if (pixels.size() < static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u) return;
        if (src.pixels.size() < static_cast<std::size_t>(src.width) * static_cast<std::size_t>(src.height) * 4u) return;
        for (std::int32_t sy = 0; sy < src.height; ++sy) {
            std::int32_t dy = dst_y + sy;
            if (dy < 0 || dy >= height) continue;
            for (std::int32_t sx = 0; sx < src.width; ++sx) {
                std::int32_t dx = dst_x + sx;
                if (dx < 0 || dx >= width) continue;
                const std::size_t soff = static_cast<std::size_t>((sy * src.width + sx) * 4);
                const std::size_t doff = static_cast<std::size_t>((dy * width + dx) * 4);
                Color s{
                    static_cast<float>(src.pixels[soff + 0]) / 255.0f,
                    static_cast<float>(src.pixels[soff + 1]) / 255.0f,
                    static_cast<float>(src.pixels[soff + 2]) / 255.0f,
                    static_cast<float>(src.pixels[soff + 3]) / 255.0f
                };
                if (s.a <= 0.0005f) continue;
                Color d{
                    static_cast<float>(pixels[doff + 0]) / 255.0f,
                    static_cast<float>(pixels[doff + 1]) / 255.0f,
                    static_cast<float>(pixels[doff + 2]) / 255.0f,
                    static_cast<float>(pixels[doff + 3]) / 255.0f
                };
                Color o = detail::over_straight(d, s);
                pixels[doff + 0] = static_cast<std::uint8_t>(std::clamp(o.r, 0.0f, 1.0f) * 255.0f + 0.5f);
                pixels[doff + 1] = static_cast<std::uint8_t>(std::clamp(o.g, 0.0f, 1.0f) * 255.0f + 0.5f);
                pixels[doff + 2] = static_cast<std::uint8_t>(std::clamp(o.b, 0.0f, 1.0f) * 255.0f + 0.5f);
                pixels[doff + 3] = static_cast<std::uint8_t>(std::clamp(o.a, 0.0f, 1.0f) * 255.0f + 0.5f);
            }
        }
    }

    [[nodiscard]] auto count_pixels_in_rgb_range(
        std::int32_t min_r, std::int32_t max_r,
        std::int32_t min_g, std::int32_t max_g,
        std::int32_t min_b, std::int32_t max_b
    ) const noexcept -> std::int64_t {
        if (width <= 0 || height <= 0) return 0;
        const std::size_t n = std::min(
            pixels.size() / 4u,
            static_cast<std::size_t>(width) * static_cast<std::size_t>(height)
        );
        std::int64_t count = 0;
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t off = i * 4u;
            const std::int32_t r = pixels[off + 0];
            const std::int32_t g = pixels[off + 1];
            const std::int32_t b = pixels[off + 2];
            if (r >= min_r && r <= max_r && g >= min_g && g <= max_g && b >= min_b && b <= max_b) {
                ++count;
            }
        }
        return count;
    }

    [[nodiscard]] auto luma_spread() const noexcept -> float {
        if (width <= 0 || height <= 0 || pixels.size() < 4) return 0.0f;
        const std::size_t n = std::min(
            pixels.size() / 4u,
            static_cast<std::size_t>(width) * static_cast<std::size_t>(height)
        );
        if (n == 0) return 0.0f;
        float lo = 1.0f;
        float hi = 0.0f;
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t off = i * 4u;
            float luma = (0.2126f * static_cast<float>(pixels[off + 0]) +
                          0.7152f * static_cast<float>(pixels[off + 1]) +
                          0.0722f * static_cast<float>(pixels[off + 2])) / 255.0f;
            if (luma < lo) lo = luma;
            if (luma > hi) hi = luma;
        }
        return hi - lo;
    }

    [[nodiscard]] auto mean_abs_diff(const Image& other) const noexcept -> float {
        if (width <= 0 || height <= 0 || width != other.width || height != other.height) {
            return 1.0f;
        }
        const std::size_t n = std::min({
            pixels.size(),
            other.pixels.size(),
            static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u
        });
        if (n == 0) return 0.0f;
        double acc = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            acc += std::abs(static_cast<double>(pixels[i]) - static_cast<double>(other.pixels[i])) / 255.0;
        }
        return static_cast<float>(acc / static_cast<double>(n));
    }

    void draw_rect(float x, float y, float w, float h, Color fill) {
        std::array<cfire::gfx::DrawCmd, 1> cmd{
            cfire::gfx::make_rect_cmd(x, y, w, h, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, fill, Color{0,0,0,0})
        };
        cfire_raster_render_cmds(pixels.data(), pixels.size(), width, height, cmd.data(), cmd.size());
    }

    void draw_rounded_rect(float x, float y, float w, float h, float radius, float border_w, Color fill, Color border) {
        std::array<cfire::gfx::DrawCmd, 1> cmd{
            cfire::gfx::make_rect_cmd(x, y, w, h, radius, radius, radius, radius, border_w, fill, border)
        };
        cfire_raster_render_cmds(pixels.data(), pixels.size(), width, height, cmd.data(), cmd.size());
    }

    void draw_dashed_rect(float x, float y, float w, float h, float radius, float border_w, float dash_len, Color fill, Color border) {
        std::array<cfire::gfx::DrawCmd, 1> cmd{
            cfire::gfx::make_rect_cmd(x, y, w, h, radius, radius, radius, radius, border_w, fill, border, cfire::gfx::CMD_FLAG_DASHED, dash_len)
        };
        cfire_raster_render_cmds(pixels.data(), pixels.size(), width, height, cmd.data(), cmd.size());
    }

    void draw_circle(float cx, float cy, float radius, float border_w, Color fill, Color border) {
        std::array<cfire::gfx::DrawCmd, 1> cmd{
            cfire::gfx::make_circle_cmd(cx, cy, radius, border_w, fill, border)
        };
        cfire_raster_render_cmds(pixels.data(), pixels.size(), width, height, cmd.data(), cmd.size());
    }

    void draw_line(float x1, float y1, float x2, float y2, float thickness, Color col, bool dashed = false) {
        std::array<cfire::gfx::DrawCmd, 1> cmd{
            cfire::gfx::make_line_cmd(x1, y1, x2, y2, thickness, col, dashed ? cfire::gfx::CMD_FLAG_DASHED : 0u)
        };
        cfire_raster_render_cmds(pixels.data(), pixels.size(), width, height, cmd.data(), cmd.size());
    }

    void draw_tri(float x0, float y0, float x1, float y1, float x2, float y2, Color col) {
        std::array<cfire::gfx::DrawCmd, 1> cmd{
            cfire::gfx::make_tri_cmd(x0, y0, x1, y1, x2, y2, col)
        };
        cfire_raster_render_cmds(pixels.data(), pixels.size(), width, height, cmd.data(), cmd.size());
    }

    void draw_arc(
        float x0, float y0, float cx, float cy, float x1, float y1,
        float thickness, Color col, bool dashed = false, bool arrowhead = false
    ) {
        cfire_raster_draw_arc(
            pixels.data(), pixels.size(), width, height,
            x0, y0, cx, cy, x1, y1, thickness,
            col.r, col.g, col.b, col.a, dashed, arrowhead
        );
    }

    void draw_icon(float cx, float cy, float size_pt, Icon icon, float thickness, Color col) {
        cfire_raster_draw_icon(
            pixels.data(), pixels.size(), width, height,
            cx, cy, size_pt, static_cast<std::int32_t>(icon),
            thickness, col.r, col.g, col.b, col.a
        );
    }

    void draw_text(
        float x, float y, float size_pt, Align align, std::int32_t font_id,
        Color col, std::string_view text
    ) {
        cfire_raster_draw_text(
            pixels.data(), pixels.size(), width, height,
            x, y, size_pt, static_cast<std::int32_t>(align), font_id,
            col.r, col.g, col.b, col.a, cfire::abi::view(text)
        );
    }
};

[[nodiscard]] inline auto create(
    std::int32_t width,
    std::int32_t height,
    Color fill = Color{0.0f, 0.0f, 0.0f, 0.0f}
) -> Image {
    Image img{};
    if (width <= 0 || height <= 0) return img;
    img.width = width;
    img.height = height;
    img.clear(fill);
    return img;
}

[[nodiscard]] inline auto encode_png(const Image& img)
    -> std::expected<std::vector<std::uint8_t>, cfire::Error>
{
    cfire_owned_bytes out{};
    cfire_error err{};
    if (cfire_raster_encode_png(img.pixels.data(), img.pixels.size(), img.width, img.height, &out, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_bytes(out);
}

[[nodiscard]] inline auto encode_jpeg(const Image& img, std::int32_t quality = 90)
    -> std::expected<std::vector<std::uint8_t>, cfire::Error>
{
    cfire_owned_bytes out{};
    cfire_error err{};
    if (cfire_raster_encode_jpeg(img.pixels.data(), img.pixels.size(), img.width, img.height, quality, &out, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_bytes(out);
}

[[nodiscard]] inline auto decode_image(std::span<const std::uint8_t> data)
    -> std::expected<Image, cfire::Error>
{
    Image img{};
    cfire_owned_bytes px{};
    cfire_error err{};
    if (cfire_raster_decode_image(cfire::abi::bytes_view(data), &img.width, &img.height, &px, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    img.pixels = cfire::abi::take_bytes(px);
    return img;
}

[[nodiscard]] inline auto save_png(const Image& img, std::string_view path)
    -> std::expected<void, cfire::Error>
{
    cfire_error err{};
    if (cfire_raster_save_png(img.pixels.data(), img.pixels.size(), img.width, img.height, cfire::abi::view(path), &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return {};
}

[[nodiscard]] inline auto save_jpeg(const Image& img, std::string_view path, std::int32_t quality = 90)
    -> std::expected<void, cfire::Error>
{
    cfire_error err{};
    if (cfire_raster_save_jpeg(img.pixels.data(), img.pixels.size(), img.width, img.height, quality, cfire::abi::view(path), &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return {};
}

[[nodiscard]] inline auto load_image(std::string_view path)
    -> std::expected<Image, cfire::Error>
{
    Image img{};
    cfire_owned_bytes px{};
    cfire_error err{};
    if (cfire_raster_load_image(cfire::abi::view(path), &img.width, &img.height, &px, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    img.pixels = cfire::abi::take_bytes(px);
    return img;
}

[[nodiscard]] inline auto font_id(FontRole role) noexcept -> std::int32_t {
    return cfire_raster_font_id(static_cast<std::int32_t>(role));
}

[[nodiscard]] inline auto load_font(std::string_view path)
    -> std::expected<std::int32_t, cfire::Error>
{
    std::int32_t id = 0;
    cfire_error err{};
    if (cfire_raster_load_font(cfire::abi::view(path), &id, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return id;
}

[[nodiscard]] inline auto load_font_bytes(std::span<const std::uint8_t> data)
    -> std::expected<std::int32_t, cfire::Error>
{
    std::int32_t id = 0;
    cfire_error err{};
    if (cfire_raster_load_font_bytes(cfire::abi::bytes_view(data), &id, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return id;
}

[[nodiscard]] inline auto set_font(FontRole role, std::string_view path)
    -> std::expected<void, cfire::Error>
{
    cfire_error err{};
    if (cfire_raster_set_font(static_cast<std::int32_t>(role), cfire::abi::view(path), &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return {};
}

[[nodiscard]] inline auto set_font_bytes(FontRole role, std::span<const std::uint8_t> data)
    -> std::expected<void, cfire::Error>
{
    cfire_error err{};
    if (cfire_raster_set_font_bytes(static_cast<std::int32_t>(role), cfire::abi::bytes_view(data), &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return {};
}

[[nodiscard]] inline auto measure_text(std::string_view text, float size_pt, std::int32_t font_id = 0) -> TextMetrics {
    auto m = cfire_raster_measure_text(cfire::abi::view(text), size_pt, font_id);
    return TextMetrics{m.width, m.height, m.ascent, m.descent};
}

[[nodiscard]] inline auto wrap_text(std::string_view text, float max_width, float size_pt, std::int32_t font_id = 0)
    -> std::vector<std::string>
{
    cfire_owned_str* lines = nullptr;
    std::size_t count = 0;
    cfire_raster_wrap_text(cfire::abi::view(text), max_width, size_pt, font_id, &lines, &count);
    std::vector<std::string> out;
    if (lines && count > 0) {
        out.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            out.emplace_back(cfire::abi::to_sv(lines[i]));
        }
        cfire_raster_free_wrapped_lines(lines, count);
    }
    return out;
}

} // namespace cfire::raster
