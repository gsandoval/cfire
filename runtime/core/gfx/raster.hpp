#pragma once

#include "draw_cmd.hpp"
#include "font_atlas.hpp"
#include "icons.hpp"
#include "sdf_cpu.hpp"
#include "../fs.hpp"
#include "../../vendor/stb/stb_cfire.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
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

struct SharedRasterFont {
    std::mutex mtx{};
    cfire::gfx::FontAtlas atlas{};
};

inline auto font_state() -> SharedRasterFont& {
    static SharedRasterFont state{};
    return state;
}

inline void stbi_vec_write_cb(void* ctx, void* data, int size) {
    if (!ctx || !data || size <= 0) return;
    auto* out = static_cast<std::vector<std::uint8_t>*>(ctx);
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    out->insert(out->end(), bytes, bytes + size);
}

inline void render_single_cmd(
    std::vector<std::uint8_t>& pixels,
    std::int32_t width,
    std::int32_t height,
    std::span<const cfire::gfx::DrawCmd> cmds
) {
    static const std::unordered_map<std::uint32_t, cfire::gfx::RgbaTextureView> kEmptyTex{};
    auto& fs = font_state();
    std::lock_guard<std::mutex> lock(fs.mtx);
    cfire::gfx::render_commands_cpu(
        pixels, width, height, 1.0f, Color{0.0f, 0.0f, 0.0f, 0.0f}, false,
        cmds, fs.atlas, kEmptyTex, nullptr, 0.0f
    );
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
                Color o = cfire::gfx::sdf_detail::over_straight(d, s);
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
        detail::render_single_cmd(pixels, width, height, cmd);
    }

    void draw_rounded_rect(float x, float y, float w, float h, float radius, float border_w, Color fill, Color border) {
        std::array<cfire::gfx::DrawCmd, 1> cmd{
            cfire::gfx::make_rect_cmd(x, y, w, h, radius, radius, radius, radius, border_w, fill, border)
        };
        detail::render_single_cmd(pixels, width, height, cmd);
    }

    void draw_dashed_rect(float x, float y, float w, float h, float radius, float border_w, float dash_len, Color fill, Color border) {
        std::array<cfire::gfx::DrawCmd, 1> cmd{
            cfire::gfx::make_rect_cmd(x, y, w, h, radius, radius, radius, radius, border_w, fill, border, cfire::gfx::CMD_FLAG_DASHED, dash_len)
        };
        detail::render_single_cmd(pixels, width, height, cmd);
    }

    void draw_circle(float cx, float cy, float radius, float border_w, Color fill, Color border) {
        std::array<cfire::gfx::DrawCmd, 1> cmd{
            cfire::gfx::make_circle_cmd(cx, cy, radius, border_w, fill, border)
        };
        detail::render_single_cmd(pixels, width, height, cmd);
    }

    void draw_line(float x1, float y1, float x2, float y2, float thickness, Color col, bool dashed = false) {
        std::array<cfire::gfx::DrawCmd, 1> cmd{
            cfire::gfx::make_line_cmd(x1, y1, x2, y2, thickness, col, dashed ? cfire::gfx::CMD_FLAG_DASHED : 0u)
        };
        detail::render_single_cmd(pixels, width, height, cmd);
    }

    void draw_tri(float x0, float y0, float x1, float y1, float x2, float y2, Color col) {
        std::array<cfire::gfx::DrawCmd, 1> cmd{
            cfire::gfx::make_tri_cmd(x0, y0, x1, y1, x2, y2, col)
        };
        detail::render_single_cmd(pixels, width, height, cmd);
    }

    void draw_arc(
        float x0, float y0, float cx, float cy, float x1, float y1,
        float thickness, Color col, bool dashed = false, bool arrowhead = false
    ) {
        std::vector<cfire::gfx::DrawCmd> cmds;
        cmds.push_back(cfire::gfx::make_quad_bezier_cmd(x0, y0, cx, cy, x1, y1, thickness, col, dashed));
        if (arrowhead) {
            cfire::gfx::emit_arrowhead(cmds, x1, y1, x1 - cx, y1 - cy, std::max(7.0f, thickness * 3.5f), thickness, col);
        }
        detail::render_single_cmd(pixels, width, height, cmds);
    }

    void draw_icon(float cx, float cy, float size_pt, Icon icon, float thickness, Color col) {
        std::vector<cfire::gfx::DrawCmd> cmds;
        cfire::gfx::emit_icon(cmds, cx, cy, size_pt, icon, thickness, col);
        detail::render_single_cmd(pixels, width, height, cmds);
    }

    void draw_text(
        float x, float y, float size_pt, Align align, std::int32_t font_id,
        Color col, std::string_view text
    ) {
        if (text.empty() || width <= 0 || height <= 0) return;
        static const std::unordered_map<std::uint32_t, cfire::gfx::RgbaTextureView> kEmptyTex{};
        auto& fs = detail::font_state();
        std::lock_guard<std::mutex> lock(fs.mtx);
        std::vector<cfire::gfx::DrawCmd> cmds;
        fs.atlas.layout_glyphs(x, y, size_pt, align, font_id, text, cfire::gfx::kUnclippedBounds, col, cmds);
        cfire::gfx::render_commands_cpu(
            pixels, width, height, 1.0f, Color{0.0f, 0.0f, 0.0f, 0.0f}, false,
            cmds, fs.atlas, kEmptyTex, nullptr, 0.0f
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
    if (img.width <= 0 || img.height <= 0 ||
        img.pixels.size() < static_cast<std::size_t>(img.width) * static_cast<std::size_t>(img.height) * 4u) {
        return cfire::make_error("encode_png: invalid image dimensions or pixel buffer");
    }
    std::vector<std::uint8_t> out;
    int ok = stbi_write_png_to_func(
        detail::stbi_vec_write_cb, &out,
        img.width, img.height, 4,
        img.pixels.data(), img.width * 4
    );
    if (ok == 0 || out.empty()) {
        return cfire::make_error("encode_png failed");
    }
    return out;
}

[[nodiscard]] inline auto encode_jpeg(const Image& img, std::int32_t quality = 90)
    -> std::expected<std::vector<std::uint8_t>, cfire::Error>
{
    if (img.width <= 0 || img.height <= 0 ||
        img.pixels.size() < static_cast<std::size_t>(img.width) * static_cast<std::size_t>(img.height) * 4u) {
        return cfire::make_error("encode_jpeg: invalid image dimensions or pixel buffer");
    }
    std::vector<std::uint8_t> out;
    int ok = stbi_write_jpg_to_func(
        detail::stbi_vec_write_cb, &out,
        img.width, img.height, 4,
        img.pixels.data(), std::clamp(quality, 1, 100)
    );
    if (ok == 0 || out.empty()) {
        return cfire::make_error("encode_jpeg failed");
    }
    return out;
}

[[nodiscard]] inline auto decode_image(std::span<const std::uint8_t> data)
    -> std::expected<Image, cfire::Error>
{
    if (data.empty()) {
        return cfire::make_error("decode_image: empty buffer");
    }
    int w = 0, h = 0, comp = 0;
    stbi_uc* raw = stbi_load_from_memory(
        data.data(), static_cast<int>(data.size()), &w, &h, &comp, 4
    );
    if (!raw || w <= 0 || h <= 0) {
        if (raw) stbi_image_free(raw);
        const char* reason = stbi_failure_reason();
        return cfire::make_error(std::format("decode_image failed: {}", reason ? reason : "unknown error"));
    }
    Image img{};
    img.width = w;
    img.height = h;
    const std::size_t total = static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u;
    img.pixels.assign(raw, raw + total);
    stbi_image_free(raw);
    return img;
}

[[nodiscard]] inline auto save_png(const Image& img, const std::filesystem::path& path)
    -> std::expected<void, cfire::Error>
{
    auto bytes = encode_png(img);
    if (!bytes) return std::unexpected(bytes.error());
    return cfire::fs::write_bytes(path, *bytes);
}

[[nodiscard]] inline auto save_jpeg(const Image& img, const std::filesystem::path& path, std::int32_t quality = 90)
    -> std::expected<void, cfire::Error>
{
    auto bytes = encode_jpeg(img, quality);
    if (!bytes) return std::unexpected(bytes.error());
    return cfire::fs::write_bytes(path, *bytes);
}

[[nodiscard]] inline auto load_image(const std::filesystem::path& path)
    -> std::expected<Image, cfire::Error>
{
    auto bytes = cfire::fs::read_bytes(path);
    if (!bytes) return std::unexpected(bytes.error());
    return decode_image(*bytes);
}

[[nodiscard]] inline auto font_id(FontRole role) noexcept -> std::int32_t {
    return cfire::gfx::font_role_id(role);
}

[[nodiscard]] inline auto load_font(const std::filesystem::path& path)
    -> std::expected<std::int32_t, cfire::Error>
{
    auto& fs = detail::font_state();
    std::lock_guard<std::mutex> lock(fs.mtx);
    return fs.atlas.load_font(path);
}

[[nodiscard]] inline auto load_font_bytes(std::span<const std::uint8_t> data)
    -> std::expected<std::int32_t, cfire::Error>
{
    auto& fs = detail::font_state();
    std::lock_guard<std::mutex> lock(fs.mtx);
    return fs.atlas.load_font_bytes(std::vector<std::uint8_t>(data.begin(), data.end()));
}

[[nodiscard]] inline auto set_font(FontRole role, const std::filesystem::path& path)
    -> std::expected<void, cfire::Error>
{
    auto& fs = detail::font_state();
    std::lock_guard<std::mutex> lock(fs.mtx);
    return fs.atlas.set_role_font(role, path);
}

[[nodiscard]] inline auto set_font_bytes(FontRole role, std::span<const std::uint8_t> data)
    -> std::expected<void, cfire::Error>
{
    auto& fs = detail::font_state();
    std::lock_guard<std::mutex> lock(fs.mtx);
    return fs.atlas.set_role_font_bytes(role, std::vector<std::uint8_t>(data.begin(), data.end()));
}

[[nodiscard]] inline auto measure_text(std::string_view text, float size_pt, std::int32_t font_id = 0) -> TextMetrics {
    auto& fs = detail::font_state();
    std::lock_guard<std::mutex> lock(fs.mtx);
    return fs.atlas.measure_text(text, size_pt, font_id);
}

[[nodiscard]] inline auto wrap_text(std::string_view text, float max_width, float size_pt, std::int32_t font_id = 0)
    -> std::vector<std::string>
{
    auto& fs = detail::font_state();
    std::lock_guard<std::mutex> lock(fs.mtx);
    return fs.atlas.wrap_text(text, max_width, size_pt, font_id);
}

} // namespace cfire::raster
