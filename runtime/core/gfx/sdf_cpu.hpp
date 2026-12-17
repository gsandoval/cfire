#pragma once

#include "draw_cmd.hpp"
#include "font_atlas.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <span>
#include <unordered_map>
#include <vector>

namespace cfire::gfx {

struct RgbaTextureView {
    std::int32_t width = 0;
    std::int32_t height = 0;
    const std::uint8_t* pixels = nullptr; // RGBA8 tightly packed
};

using CustomCpuEvalFn = std::function<Color(
    std::uint32_t effect_id,
    float local_x, float local_y,
    float size_w, float size_h,
    const DrawCmd& cmd,
    float time_sec,
    float aa
)>;

namespace sdf_detail {

[[nodiscard]] inline auto smoothstep(float e0, float e1, float x) noexcept -> float {
    float span = e1 - e0;
    if (std::abs(span) < 1e-6f) return x < e0 ? 0.0f : 1.0f;
    float t = std::clamp((x - e0) / span, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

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

[[nodiscard]] inline auto sd_rounded_box(float px, float py, float bx, float by, float r) noexcept -> float {
    float rad = std::clamp(r, 0.0f, std::min(bx, by));
    float qx = std::abs(px) - bx + rad;
    float qy = std::abs(py) - by + rad;
    float ox = std::max(qx, 0.0f);
    float oy = std::max(qy, 0.0f);
    return std::min(std::max(qx, qy), 0.0f) + std::hypot(ox, oy) - rad;
}

[[nodiscard]] inline auto sd_segment(float px, float py, float ax, float ay, float bx, float by, float* out_h = nullptr) noexcept -> float {
    float pax = px - ax;
    float pay = py - ay;
    float bax = bx - ax;
    float bay = by - ay;
    float len2 = std::max(bax * bax + bay * bay, 1e-5f);
    float h = std::clamp((pax * bax + pay * bay) / len2, 0.0f, 1.0f);
    if (out_h) *out_h = h;
    return std::hypot(pax - bax * h, pay - bay * h);
}

[[nodiscard]] inline auto sd_triangle(
    float px, float py,
    float x0, float y0,
    float x1, float y1,
    float x2, float y2
) noexcept -> float {
    auto dot2 = [](float x, float y) noexcept -> float { return x * x + y * y; };
    float e0x = x1 - x0, e0y = y1 - y0;
    float e1x = x2 - x1, e1y = y2 - y1;
    float e2x = x0 - x2, e2y = y0 - y2;
    float v0x = px - x0, v0y = py - y0;
    float v1x = px - x1, v1y = py - y1;
    float v2x = px - x2, v2y = py - y2;

    float k0 = std::clamp((v0x * e0x + v0y * e0y) / std::max(dot2(e0x, e0y), 1e-6f), 0.0f, 1.0f);
    float k1 = std::clamp((v1x * e1x + v1y * e1y) / std::max(dot2(e1x, e1y), 1e-6f), 0.0f, 1.0f);
    float k2 = std::clamp((v2x * e2x + v2y * e2y) / std::max(dot2(e2x, e2y), 1e-6f), 0.0f, 1.0f);

    float pq0x = v0x - e0x * k0, pq0y = v0y - e0y * k0;
    float pq1x = v1x - e1x * k1, pq1y = v1y - e1y * k1;
    float pq2x = v2x - e2x * k2, pq2y = v2y - e2y * k2;

    float s = ((e0x * e2y - e0y * e2x) >= 0.0f) ? 1.0f : -1.0f;
    float dx = std::min({dot2(pq0x, pq0y), dot2(pq1x, pq1y), dot2(pq2x, pq2y)});
    float dy = std::min({
        s * (v0x * e0y - v0y * e0x),
        s * (v1x * e1y - v1y * e1x),
        s * (v2x * e2y - v2y * e2x)
    });
    return -std::sqrt(dx) * ((dy >= 0.0f) ? 1.0f : -1.0f);
}

[[nodiscard]] inline auto sample_r8_bilinear(const std::uint8_t* tex, std::int32_t w, std::int32_t h, float u, float v) noexcept -> float {
    if (!tex || w <= 0 || h <= 0) return 0.0f;
    float fx = std::clamp(u, 0.0f, 1.0f) * static_cast<float>(w) - 0.5f;
    float fy = std::clamp(v, 0.0f, 1.0f) * static_cast<float>(h) - 0.5f;
    std::int32_t x0 = std::clamp(static_cast<std::int32_t>(std::floor(fx)), 0, w - 1);
    std::int32_t y0 = std::clamp(static_cast<std::int32_t>(std::floor(fy)), 0, h - 1);
    std::int32_t x1 = std::min(x0 + 1, w - 1);
    std::int32_t y1 = std::min(y0 + 1, h - 1);
    float tx = std::clamp(fx - static_cast<float>(x0), 0.0f, 1.0f);
    float ty = std::clamp(fy - static_cast<float>(y0), 0.0f, 1.0f);
    float a00 = static_cast<float>(tex[y0 * w + x0]) / 255.0f;
    float a10 = static_cast<float>(tex[y0 * w + x1]) / 255.0f;
    float a01 = static_cast<float>(tex[y1 * w + x0]) / 255.0f;
    float a11 = static_cast<float>(tex[y1 * w + x1]) / 255.0f;
    float r0 = a00 + (a10 - a00) * tx;
    float r1 = a01 + (a11 - a01) * tx;
    return r0 + (r1 - r0) * ty;
}

[[nodiscard]] inline auto sample_rgba8_bilinear(const RgbaTextureView& view, float u, float v) noexcept -> Color {
    if (!view.pixels || view.width <= 0 || view.height <= 0) return Color{0,0,0,0};
    float fx = std::clamp(u, 0.0f, 1.0f) * static_cast<float>(view.width) - 0.5f;
    float fy = std::clamp(v, 0.0f, 1.0f) * static_cast<float>(view.height) - 0.5f;
    std::int32_t x0 = std::clamp(static_cast<std::int32_t>(std::floor(fx)), 0, view.width - 1);
    std::int32_t y0 = std::clamp(static_cast<std::int32_t>(std::floor(fy)), 0, view.height - 1);
    std::int32_t x1 = std::min(x0 + 1, view.width - 1);
    std::int32_t y1 = std::min(y0 + 1, view.height - 1);
    float tx = std::clamp(fx - static_cast<float>(x0), 0.0f, 1.0f);
    float ty = std::clamp(fy - static_cast<float>(y0), 0.0f, 1.0f);
    auto load_px = [&](std::int32_t x, std::int32_t y) noexcept -> Color {
        const std::size_t off = static_cast<std::size_t>((y * view.width + x) * 4);
        return Color{
            static_cast<float>(view.pixels[off + 0]) / 255.0f,
            static_cast<float>(view.pixels[off + 1]) / 255.0f,
            static_cast<float>(view.pixels[off + 2]) / 255.0f,
            static_cast<float>(view.pixels[off + 3]) / 255.0f
        };
    };
    Color c00 = load_px(x0, y0);
    Color c10 = load_px(x1, y0);
    Color c01 = load_px(x0, y1);
    Color c11 = load_px(x1, y1);
    auto lerp_c = [](Color a, Color b, float t) noexcept -> Color {
        return Color{
            a.r + (b.r - a.r) * t,
            a.g + (b.g - a.g) * t,
            a.b + (b.b - a.b) * t,
            a.a + (b.a - a.a) * t
        };
    };
    return lerp_c(lerp_c(c00, c10, tx), lerp_c(c01, c11, tx), ty);
}

[[nodiscard]] inline auto eval_cmd_pixel(
    const DrawCmd& cmd,
    float world_x, float world_y,
    float aa,
    float time_sec,
    const FontAtlas& atlas,
    const std::unordered_map<std::uint32_t, RgbaTextureView>& textures,
    const CustomCpuEvalFn* custom_cb
) noexcept -> Color {
    const float local_x = world_x - cmd.bounds[0];
    const float local_y = world_y - cmd.bounds[1];
    const float size_w = std::max(cmd.bounds[2], 1e-4f);
    const float size_h = std::max(cmd.bounds[3], 1e-4f);
    const float u_norm = local_x / size_w;
    const float v_norm = local_y / size_h;

    const auto kind = static_cast<CmdKind>(cmd.kind);
    switch (kind) {
        case CmdKind::Glyph: {
            float u = cmd.geom[0] + (cmd.geom[2] - cmd.geom[0]) * u_norm;
            float v = cmd.geom[1] + (cmd.geom[3] - cmd.geom[1]) * v_norm;
            float a = sample_r8_bilinear(atlas.pixels.data(), atlas.atlas_size, atlas.atlas_size, u, v);
            return Color{cmd.fill[0], cmd.fill[1], cmd.fill[2], cmd.fill[3] * a};
        }
        case CmdKind::Texture: {
            const std::uint32_t slot = (cmd.flags >> CMD_SLOT_SHIFT) & 0xFFFFu;
            auto it = textures.find(slot);
            if (it == textures.end()) return Color{0, 0, 0, 0};
            float u = cmd.geom[0] + (cmd.geom[2] - cmd.geom[0]) * u_norm;
            float v = cmd.geom[1] + (cmd.geom[3] - cmd.geom[1]) * v_norm;
            Color tex_c = sample_rgba8_bilinear(it->second, u, v);
            float mask_a = 1.0f;
            if (cmd.extra0 > 0.0f) {
                float hx = size_w * 0.5f;
                float hy = size_h * 0.5f;
                float d = sd_rounded_box(local_x - hx, local_y - hy, hx, hy, cmd.extra0);
                mask_a = 1.0f - smoothstep(-aa, aa, d);
            }
            return Color{
                tex_c.r * cmd.fill[0],
                tex_c.g * cmd.fill[1],
                tex_c.b * cmd.fill[2],
                tex_c.a * cmd.fill[3] * mask_a
            };
        }
        case CmdKind::Rect: {
            float hx = size_w * 0.5f;
            float hy = size_h * 0.5f;
            float px = local_x - hx;
            float py = local_y - hy;
            if ((cmd.flags & CMD_FLAG_GLOW) != 0u) {
                float spread = std::max(cmd.extra1, 1.0f);
                float ihx = std::max(0.5f, hx - spread);
                float ihy = std::max(0.5f, hy - spread);
                float r = (py < 0.0f) ? ((px < 0.0f) ? cmd.geom[0] : cmd.geom[1])
                                      : ((px < 0.0f) ? cmd.geom[3] : cmd.geom[2]);
                float d = sd_rounded_box(px, py, ihx, ihy, r);
                float glow = (d <= 0.0f) ? 1.0f : std::exp(-d * (2.6f / spread));
                float fade = 1.0f - smoothstep(spread * 0.7f, spread, d);
                return Color{cmd.fill[0], cmd.fill[1], cmd.fill[2], cmd.fill[3] * glow * fade};
            }
            float r = (py < 0.0f) ? ((px < 0.0f) ? cmd.geom[0] : cmd.geom[1])
                                  : ((px < 0.0f) ? cmd.geom[3] : cmd.geom[2]);
            float d = sd_rounded_box(px, py, hx, hy, r);
            float fill_a = 1.0f - smoothstep(-aa, aa, d);
            Color out_col{cmd.fill[0], cmd.fill[1], cmd.fill[2], cmd.fill[3] * fill_a};
            if (cmd.extra0 > 0.0f && cmd.border[3] > 0.001f) {
                float b_a = (1.0f - smoothstep(-aa, aa, d)) * smoothstep(-cmd.extra0 - aa, -cmd.extra0 + aa, d);
                if ((cmd.flags & CMD_FLAG_DASHED) != 0u) {
                    float dash_cyc = cmd.extra1 > 0.5f ? cmd.extra1 : 8.0f;
                    float perim = std::fmod(std::abs(px) + std::abs(py), dash_cyc);
                    if (perim > dash_cyc * 0.575f) b_a = 0.0f;
                }
                Color b_col{cmd.border[0], cmd.border[1], cmd.border[2], cmd.border[3] * b_a};
                out_col = over_straight(out_col, b_col);
            }
            return out_col;
        }
        case CmdKind::Circle: {
            float px = world_x - cmd.geom[0];
            float py = world_y - cmd.geom[1];
            float rad = cmd.geom[2];
            float bw = cmd.geom[3];
            float d = std::hypot(px, py) - rad;
            float fill_a = 1.0f - smoothstep(-aa, aa, d);
            Color out_col{cmd.fill[0], cmd.fill[1], cmd.fill[2], cmd.fill[3] * fill_a};
            if (bw > 0.0f && cmd.border[3] > 0.001f) {
                float b_a = (1.0f - smoothstep(-aa, aa, d)) * smoothstep(-bw - aa, -bw + aa, d);
                if ((cmd.flags & CMD_FLAG_DASHED) != 0u) {
                    float count = cmd.extra0 > 0.5f ? cmd.extra0 : 8.0f;
                    float ang = std::atan2(py, px) + cmd.extra1;
                    constexpr float kTwoPi = 6.28318530717958647692f;
                    float cyc = std::fmod((ang + kTwoPi * 2.0f) * count / kTwoPi, 1.0f);
                    if (cyc > 0.60f) b_a *= 0.2f;
                }
                Color b_col{cmd.border[0], cmd.border[1], cmd.border[2], cmd.border[3] * b_a};
                out_col = over_straight(out_col, b_col);
            }
            return out_col;
        }
        case CmdKind::Line: {
            float h = 0.0f;
            float dist = sd_segment(world_x, world_y, cmd.geom[0], cmd.geom[1], cmd.geom[2], cmd.geom[3], &h);
            float seg_len = std::hypot(cmd.geom[2] - cmd.geom[0], cmd.geom[3] - cmd.geom[1]);
            float along = h * seg_len;
            float half_w = std::max(cmd.extra0, 0.8f) * 0.5f;
            std::uint32_t cad = (cmd.flags & CMD_CADENCE_MASK) >> CMD_CADENCE_SHIFT;
            if ((cmd.flags & CMD_FLAG_DASHED) != 0u && cad == 0u) cad = 1u;

            float dash_mask = 1.0f;
            if (cad == 1u) {
                float dash_cyc = cmd.extra1 > 0.5f && ((cmd.flags & CMD_FLAG_GLOW) == 0u) ? cmd.extra1 : 8.0f;
                if (std::fmod(along, dash_cyc) > dash_cyc * 0.56f) dash_mask = 0.0f;
            } else if (cad == 2u) {
                if (std::fmod(along, 16.0f) > 10.5f) dash_mask = 0.25f;
            } else if (cad == 3u) {
                if (std::fmod(along, 9.0f) > 5.0f) dash_mask = 0.25f;
            } else if (cad == 4u) {
                float rail = std::abs(dist - (half_w + 2.0f));
                float rail_a = 1.0f - smoothstep(0.5f, 1.3f, rail);
                dash_mask = std::max(0.35f, rail_a);
            } else if (cad == 5u) {
                float cyc = std::fmod(along, 16.0f);
                if ((cyc > 7.5f && cyc < 10.0f) || cyc > 13.0f) dash_mask = 0.25f;
            }

            float core_a = (1.0f - smoothstep(half_w - aa, half_w + aa, dist)) * dash_mask;
            if ((cmd.flags & CMD_FLAG_GLOW) != 0u) {
                float bloom_r = std::max(cmd.extra1, 4.0f);
                float inner_hot = (1.0f - smoothstep(half_w * 0.35f - aa, half_w * 0.35f + aa, dist)) * dash_mask;
                float halo_a = std::exp(-std::max(dist - half_w, 0.0f) * (2.6f / bloom_r)) * 0.42f * dash_mask;
                float out_a = std::max(core_a, halo_a);
                float rr = cmd.fill[0] + (1.0f - cmd.fill[0]) * inner_hot * 0.45f;
                float gg = cmd.fill[1] + (1.0f - cmd.fill[1]) * inner_hot * 0.45f;
                float bb = cmd.fill[2] + (1.0f - cmd.fill[2]) * inner_hot * 0.45f;
                if ((cmd.flags & CMD_FLAG_CASING) != 0u) {
                    float case_hw = half_w + 2.2f;
                    float casing_a = (1.0f - smoothstep(case_hw - aa, case_hw + aa, dist)) * (1.0f - core_a);
                    if (casing_a > out_a * 0.6f) {
                        float k = std::clamp(out_a / std::max(casing_a, 0.001f), 0.0f, 1.0f);
                        rr = 0.0431f + (rr - 0.0431f) * k;
                        gg = 0.0863f + (gg - 0.0863f) * k;
                        bb = 0.1686f + (bb - 0.1686f) * k;
                        out_a = std::max(out_a, casing_a * 0.92f);
                    }
                }
                return Color{rr, gg, bb, cmd.fill[3] * out_a};
            }
            return Color{cmd.fill[0], cmd.fill[1], cmd.fill[2], cmd.fill[3] * core_a};
        }
        case CmdKind::Tri: {
            float d = sd_triangle(world_x, world_y, cmd.geom[0], cmd.geom[1], cmd.geom[2], cmd.geom[3], cmd.extra0, cmd.extra1);
            float a = 1.0f - smoothstep(-aa, aa, d);
            return Color{cmd.fill[0], cmd.fill[1], cmd.fill[2], cmd.fill[3] * a};
        }
        case CmdKind::QuadBezier: {
            float x0 = cmd.geom[0], y0 = cmd.geom[1];
            float cx = cmd.geom[2], cy = cmd.geom[3];
            float x1 = cmd.extra0, y1 = cmd.extra1;
            float min_d = 1e6f;
            float best_t = 0.0f;
            constexpr int kSteps = 20;
            float px = x0, py = y0;
            for (int i = 1; i <= kSteps; ++i) {
                float t = static_cast<float>(i) / static_cast<float>(kSteps);
                float omt = 1.0f - t;
                float qx = omt * omt * x0 + 2.0f * omt * t * cx + t * t * x1;
                float qy = omt * omt * y0 + 2.0f * omt * t * cy + t * t * y1;
                float sd = sd_segment(world_x, world_y, px, py, qx, qy);
                if (sd < min_d) {
                    min_d = sd;
                    best_t = t;
                }
                px = qx;
                py = qy;
            }
            float half_w = std::max(cmd.border[0], 1.4f) * 0.5f;
            float arc_a = 1.0f - smoothstep(-aa, aa, min_d - half_w);
            if ((cmd.flags & CMD_FLAG_DASHED) != 0u) {
                float cyc = std::fmod(best_t * 14.0f, 1.0f);
                if (cyc > 0.58f) arc_a = 0.0f;
            }
            return Color{cmd.fill[0], cmd.fill[1], cmd.fill[2], cmd.fill[3] * arc_a};
        }
        case CmdKind::Custom: {
            if (custom_cb && *custom_cb) {
                const std::uint32_t eff_id = (cmd.flags >> CMD_SLOT_SHIFT) & 0xFFFFu;
                return (*custom_cb)(eff_id, local_x, local_y, size_w, size_h, cmd, time_sec, aa);
            }
            // Safe deterministic fallback if custom effect has no CPU callback
            return Color{cmd.fill[0], cmd.fill[1], cmd.fill[2], cmd.fill[3]};
        }
    }
    return Color{0, 0, 0, 0};
}

} // namespace sdf_detail

inline void render_commands_cpu(
    std::span<std::uint8_t> pixels_rgba8,
    std::int32_t width_px,
    std::int32_t height_px,
    float scale,
    Color clear_color,
    bool do_clear,
    std::span<const DrawCmd> cmds,
    const FontAtlas& atlas,
    const std::unordered_map<std::uint32_t, RgbaTextureView>& textures,
    const CustomCpuEvalFn* custom_cb = nullptr,
    float time_sec = 0.0f
) {
    if (width_px <= 0 || height_px <= 0) return;
    const std::size_t need = static_cast<std::size_t>(width_px) * static_cast<std::size_t>(height_px) * 4u;
    if (pixels_rgba8.size() < need) return;
    if (do_clear) {
        const auto cr = static_cast<std::uint8_t>(std::clamp(clear_color.r, 0.0f, 1.0f) * 255.0f + 0.5f);
        const auto cg = static_cast<std::uint8_t>(std::clamp(clear_color.g, 0.0f, 1.0f) * 255.0f + 0.5f);
        const auto cb = static_cast<std::uint8_t>(std::clamp(clear_color.b, 0.0f, 1.0f) * 255.0f + 0.5f);
        const auto ca = static_cast<std::uint8_t>(std::clamp(clear_color.a, 0.0f, 1.0f) * 255.0f + 0.5f);
        for (std::size_t i = 0; i < need; i += 4) {
            pixels_rgba8[i + 0] = cr;
            pixels_rgba8[i + 1] = cg;
            pixels_rgba8[i + 2] = cb;
            pixels_rgba8[i + 3] = ca;
        }
    }

    const float safe_scale = std::max(scale, 0.5f);
    const float inv_scale = 1.0f / safe_scale;
    const float aa = 0.75f / std::max(safe_scale, 1.0f);

    for (const DrawCmd& cmd : cmds) {
        if (!clip_intersects(cmd)) continue;
        const float min_wx = std::max(cmd.bounds[0], cmd.clip[0]);
        const float min_wy = std::max(cmd.bounds[1], cmd.clip[1]);
        const float max_wx = std::min(cmd.bounds[0] + cmd.bounds[2], cmd.clip[2]);
        const float max_wy = std::min(cmd.bounds[1] + cmd.bounds[3], cmd.clip[3]);
        if (max_wx <= min_wx || max_wy <= min_wy) continue;

        const std::int32_t px0 = std::clamp(static_cast<std::int32_t>(std::floor(min_wx * safe_scale)), 0, width_px);
        const std::int32_t py0 = std::clamp(static_cast<std::int32_t>(std::floor(min_wy * safe_scale)), 0, height_px);
        const std::int32_t px1 = std::clamp(static_cast<std::int32_t>(std::ceil(max_wx * safe_scale)), 0, width_px);
        const std::int32_t py1 = std::clamp(static_cast<std::int32_t>(std::ceil(max_wy * safe_scale)), 0, height_px);

        for (std::int32_t py = py0; py < py1; ++py) {
            const float world_y = (static_cast<float>(py) + 0.5f) * inv_scale;
            if (world_y < cmd.clip[1] || world_y > cmd.clip[3]) continue;
            for (std::int32_t px = px0; px < px1; ++px) {
                const float world_x = (static_cast<float>(px) + 0.5f) * inv_scale;
                if (world_x < cmd.clip[0] || world_x > cmd.clip[2]) continue;

                Color src = sdf_detail::eval_cmd_pixel(cmd, world_x, world_y, aa, time_sec, atlas, textures, custom_cb);
                if (src.a <= 0.0005f) continue;

                const std::size_t off = static_cast<std::size_t>((py * width_px + px) * 4);
                Color dst{
                    static_cast<float>(pixels_rgba8[off + 0]) / 255.0f,
                    static_cast<float>(pixels_rgba8[off + 1]) / 255.0f,
                    static_cast<float>(pixels_rgba8[off + 2]) / 255.0f,
                    static_cast<float>(pixels_rgba8[off + 3]) / 255.0f
                };
                Color out = sdf_detail::over_straight(dst, src);
                pixels_rgba8[off + 0] = static_cast<std::uint8_t>(std::clamp(out.r, 0.0f, 1.0f) * 255.0f + 0.5f);
                pixels_rgba8[off + 1] = static_cast<std::uint8_t>(std::clamp(out.g, 0.0f, 1.0f) * 255.0f + 0.5f);
                pixels_rgba8[off + 2] = static_cast<std::uint8_t>(std::clamp(out.b, 0.0f, 1.0f) * 255.0f + 0.5f);
                pixels_rgba8[off + 3] = static_cast<std::uint8_t>(std::clamp(out.a, 0.0f, 1.0f) * 255.0f + 0.5f);
            }
        }
    }
}

inline void render_commands_cpu(
    std::vector<std::uint8_t>& pixels_rgba8,
    std::int32_t width_px,
    std::int32_t height_px,
    float scale,
    Color clear_color,
    bool do_clear,
    std::span<const DrawCmd> cmds,
    const FontAtlas& atlas,
    const std::unordered_map<std::uint32_t, RgbaTextureView>& textures,
    const CustomCpuEvalFn* custom_cb = nullptr,
    float time_sec = 0.0f
) {
    if (width_px <= 0 || height_px <= 0) return;
    const std::size_t need = static_cast<std::size_t>(width_px) * static_cast<std::size_t>(height_px) * 4u;
    if (pixels_rgba8.size() != need) {
        pixels_rgba8.assign(need, 0u);
        do_clear = true;
    }
    render_commands_cpu(
        std::span<std::uint8_t>(pixels_rgba8),
        width_px, height_px, scale, clear_color, do_clear, cmds, atlas, textures, custom_cb, time_sec
    );
}

} // namespace cfire::gfx
