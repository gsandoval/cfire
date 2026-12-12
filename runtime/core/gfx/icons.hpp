#pragma once

#include "draw_cmd.hpp"
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace cfire::gfx {

enum class Icon : std::int32_t {
    ArrowRight = 0,
    ArrowLeft = 1,
    ArrowDown = 2,
    ArrowUp = 3,
    Check = 4,
    Lock = 5,
    Undo = 6,
    Close = 7,
    Star = 8,
    Grid = 9,
    Reset = 10,
    Hint = 11,
    Play = 12,
    Calendar = 13,
    Sliders = 14,
    ChevronRight = 15,
    ChevronLeft = 16,
    Book = 17,
    SoundOn = 18,
    SoundOff = 19,
    Layers = 20,
    Split = 21,
    Pinch = 22,
    ChevronUp = 23,
    ChevronDown = 24
};

inline void emit_polyline_arc(
    std::vector<DrawCmd>& cmds,
    float cx, float cy, float radius,
    float start_rad, float end_rad,
    int segments,
    float thickness,
    Color col,
    const std::array<float, 4>& clip = kUnclippedBounds
) {
    if (segments < 1 || radius <= 0.0f) return;
    float prev_x = cx + std::cos(start_rad) * radius;
    float prev_y = cy + std::sin(start_rad) * radius;
    for (int i = 1; i <= segments; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(segments);
        float ang = start_rad + (end_rad - start_rad) * t;
        float cur_x = cx + std::cos(ang) * radius;
        float cur_y = cy + std::sin(ang) * radius;
        auto cmd = make_line_cmd(prev_x, prev_y, cur_x, cur_y, thickness, col, 0u, 0.0f, clip);
        if (clip_intersects(cmd)) cmds.push_back(cmd);
        prev_x = cur_x;
        prev_y = cur_y;
    }
}

inline void emit_arrowhead(
    std::vector<DrawCmd>& cmds,
    float tip_x, float tip_y,
    float dir_x, float dir_y,
    float size_pt,
    float thickness,
    Color col,
    const std::array<float, 4>& clip = kUnclippedBounds
) {
    float len = std::hypot(dir_x, dir_y);
    if (len < 1e-5f) {
        dir_x = 1.0f;
        dir_y = 0.0f;
        len = 1.0f;
    }
    float tx = dir_x / len;
    float ty = dir_y / len;
    float px = -ty;
    float py = tx;
    float back = size_pt * 0.9f;
    float wing = size_pt * 0.56f;
    float w1x = tip_x - tx * back + px * wing;
    float w1y = tip_y - ty * back + py * wing;
    float w2x = tip_x - tx * back - px * wing;
    float w2y = tip_y - ty * back - py * wing;
    auto c1 = make_line_cmd(tip_x, tip_y, w1x, w1y, thickness, col, 0u, 0.0f, clip);
    auto c2 = make_line_cmd(tip_x, tip_y, w2x, w2y, thickness, col, 0u, 0.0f, clip);
    if (clip_intersects(c1)) cmds.push_back(c1);
    if (clip_intersects(c2)) cmds.push_back(c2);
}

inline void emit_grid_lines(
    std::vector<DrawCmd>& cmds,
    float x, float y, float w, float h,
    float step_pt, float thickness,
    Color col,
    const std::array<float, 4>& clip = kUnclippedBounds
) {
    if (step_pt <= 1.0f || w <= 0.0f || h <= 0.0f) return;
    const float th = std::max(0.5f, thickness);
    for (float gx = x + step_pt; gx < x + w - 0.5f; gx += step_pt) {
        auto c = make_line_cmd(gx, y, gx, y + h, th, col, 0u, 0.0f, clip);
        if (clip_intersects(c)) cmds.push_back(c);
    }
    for (float gy = y + step_pt; gy < y + h - 0.5f; gy += step_pt) {
        auto c = make_line_cmd(x, gy, x + w, gy, th, col, 0u, 0.0f, clip);
        if (clip_intersects(c)) cmds.push_back(c);
    }
}

inline void emit_hatch_lines(
    std::vector<DrawCmd>& cmds,
    float x, float y, float w, float h,
    float spacing_pt, float thickness,
    Color col,
    const std::array<float, 4>& clip = kUnclippedBounds
) {
    if (spacing_pt <= 1.0f || w <= 0.0f || h <= 0.0f) return;
    const float th = std::max(0.5f, thickness);
    const std::array<float, 4> local_clip{
        std::max(clip[0], x),
        std::max(clip[1], y),
        std::min(clip[2], x + w),
        std::min(clip[3], y + h)
    };
    if (local_clip[2] <= local_clip[0] || local_clip[3] <= local_clip[1]) return;
    // 45-degree diagonals spanning x - h .. x + w
    for (float d = -h; d < w + h; d += spacing_pt) {
        float x0 = x + d;
        float y0 = y;
        float x1 = x + d - h;
        float y1 = y + h;
        auto c = make_line_cmd(x0, y0, x1, y1, th, col, 0u, 0.0f, local_clip);
        if (clip_intersects(c)) cmds.push_back(c);
    }
}

inline void emit_scanlines(
    std::vector<DrawCmd>& cmds,
    float x, float y, float w, float h,
    float spacing_pt,
    Color col,
    const std::array<float, 4>& clip = kUnclippedBounds
) {
    if (spacing_pt <= 1.0f || w <= 0.0f || h <= 0.0f) return;
    for (float sy = y; sy < y + h; sy += spacing_pt) {
        auto c = make_rect_cmd(x, sy, w, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, col, Color{0,0,0,0}, 0u, 0.0f, clip);
        if (clip_intersects(c)) cmds.push_back(c);
    }
}

inline void emit_icon(
    std::vector<DrawCmd>& cmds,
    float cx, float cy, float size_pt,
    Icon icon,
    float thickness,
    Color col,
    const std::array<float, 4>& clip = kUnclippedBounds
) {
    const float s = std::max(2.0f, size_pt) * 0.36f;
    const float th = std::max(1.2f, thickness);
    auto push_l = [&](float x0, float y0, float x1, float y1, float w = -1.0f) {
        auto c = make_line_cmd(cx + x0 * s, cy + y0 * s, cx + x1 * s, cy + y1 * s, (w > 0.0f ? w : th), col, 0u, 0.0f, clip);
        if (clip_intersects(c)) cmds.push_back(c);
    };
    auto push_t = [&](float x0, float y0, float x1, float y1, float x2, float y2) {
        auto c = make_tri_cmd(cx + x0 * s, cy + y0 * s, cx + x1 * s, cy + y1 * s, cx + x2 * s, cy + y2 * s, col, clip);
        if (clip_intersects(c)) cmds.push_back(c);
    };
    auto push_r = [&](float rx, float ry, float rw, float rh, float rad, float bw, Color fill_c, Color border_c) {
        auto c = make_rect_cmd(cx + rx * s, cy + ry * s, rw * s, rh * s, rad, rad, rad, rad, bw, fill_c, border_c, 0u, 0.0f, clip);
        if (clip_intersects(c)) cmds.push_back(c);
    };

    switch (icon) {
        case Icon::ArrowRight:
            push_t(-0.6f, -0.85f, 0.9f, 0.0f, -0.6f, 0.85f);
            break;
        case Icon::ArrowLeft:
            push_t(0.6f, -0.85f, 0.6f, 0.85f, -0.9f, 0.0f);
            break;
        case Icon::ArrowDown:
            push_t(-0.85f, -0.6f, 0.85f, -0.6f, 0.0f, 0.9f);
            break;
        case Icon::ArrowUp:
            push_t(0.0f, -0.9f, 0.85f, 0.6f, -0.85f, 0.6f);
            break;
        case Icon::Check:
            push_l(-0.85f, 0.05f, -0.22f, 0.72f);
            push_l(-0.22f, 0.72f, 0.92f, -0.68f);
            break;
        case Icon::Lock: {
            push_r(-0.72f, -0.28f, 1.44f, 1.12f, 2.0f, 0.0f, col, Color{0,0,0,0});
            emit_polyline_arc(cmds, cx, cy - 0.26f * s, 0.44f * s, 3.1415926f, 6.2831853f, 8, th * 0.85f, col, clip);
            push_l(-0.44f, -0.26f, -0.44f, -0.10f, th * 0.85f);
            push_l(0.44f, -0.26f, 0.44f, -0.10f, th * 0.85f);
            break;
        }
        case Icon::Undo:
            emit_polyline_arc(cmds, cx, cy + 0.1f * s, 0.72f * s, -2.9f, 0.35f, 10, th * 0.9f, col, clip);
            push_l(-0.72f, 0.08f, -0.24f, -0.28f, th * 0.85f);
            push_l(-0.72f, 0.08f, -0.26f, 0.44f, th * 0.85f);
            break;
        case Icon::Close:
            push_l(-0.85f, -0.85f, 0.85f, 0.85f);
            push_l(-0.85f, 0.85f, 0.85f, -0.85f);
            break;
        case Icon::Star: {
            constexpr float kPi = 3.1415926535f;
            float outer_r = 1.08f * s;
            float inner_r = 0.44f * s;
            for (int i = 0; i < 5; ++i) {
                float a0 = -kPi * 0.5f + static_cast<float>(i) * (2.0f * kPi / 5.0f);
                float a1 = a0 + (kPi / 5.0f);
                float a2 = a0 - (kPi / 5.0f);
                auto c = make_tri_cmd(
                    cx + std::cos(a0) * outer_r, cy + std::sin(a0) * outer_r,
                    cx + std::cos(a1) * inner_r, cy + std::sin(a1) * inner_r,
                    cx + std::cos(a2) * inner_r, cy + std::sin(a2) * inner_r,
                    col, clip
                );
                if (clip_intersects(c)) cmds.push_back(c);
            }
            // Inner pentagon fill
            for (int i = 0; i < 3; ++i) {
                float a0 = -kPi * 0.5f + (kPi / 5.0f);
                float a1 = a0 + static_cast<float>(i + 1) * (2.0f * kPi / 5.0f);
                float a2 = a0 + static_cast<float>(i + 2) * (2.0f * kPi / 5.0f);
                auto c = make_tri_cmd(
                    cx + std::cos(a0) * inner_r, cy + std::sin(a0) * inner_r,
                    cx + std::cos(a1) * inner_r, cy + std::sin(a1) * inner_r,
                    cx + std::cos(a2) * inner_r, cy + std::sin(a2) * inner_r,
                    col, clip
                );
                if (clip_intersects(c)) cmds.push_back(c);
            }
            break;
        }
        case Icon::Grid:
            push_r(-0.92f, -0.92f, 1.84f, 1.84f, 1.5f, th * 0.75f, Color{0,0,0,0}, col);
            push_l(0.0f, -0.92f, 0.0f, 0.92f, th * 0.7f);
            push_l(-0.92f, 0.0f, 0.92f, 0.0f, th * 0.7f);
            break;
        case Icon::Reset:
            emit_polyline_arc(cmds, cx, cy, 0.72f * s, -0.05f, 5.55f, 10, th * 0.9f, col, clip);
            push_l(0.55f, -0.46f, 0.11f, -0.50f, th * 0.85f);
            push_l(0.55f, -0.46f, 0.59f, -0.90f, th * 0.85f);
            break;
        case Icon::Hint:
            emit_polyline_arc(cmds, cx, cy - 0.22f * s, 0.56f * s, -3.75f, 0.62f, 10, th * 0.88f, col, clip);
            push_l(-0.34f, 0.16f, -0.24f, 0.44f, th * 0.82f);
            push_l(0.34f, 0.16f, 0.24f, 0.44f, th * 0.82f);
            push_l(-0.26f, 0.56f, 0.26f, 0.56f, th * 0.82f);
            push_l(-0.18f, 0.80f, 0.18f, 0.80f, th * 0.82f);
            break;
        case Icon::Play:
            push_l(-0.52f, -0.76f, 0.76f, 0.0f, th * 0.9f);
            push_l(0.76f, 0.0f, -0.52f, 0.76f, th * 0.9f);
            push_l(-0.52f, 0.76f, -0.52f, -0.76f, th * 0.9f);
            break;
        case Icon::Calendar:
            push_r(-0.78f, -0.60f, 1.56f, 1.36f, 2.0f, th * 0.85f, Color{0,0,0,0}, col);
            push_l(-0.74f, -0.18f, 0.74f, -0.18f, th * 0.8f);
            push_l(-0.38f, -0.82f, -0.38f, -0.48f, th * 0.85f);
            push_l(0.38f, -0.82f, 0.38f, -0.48f, th * 0.85f);
            break;
        case Icon::Sliders:
            push_l(-0.80f, -0.56f, 0.80f, -0.56f, th * 0.8f);
            push_l(-0.80f, 0.0f, 0.80f, 0.0f, th * 0.8f);
            push_l(-0.80f, 0.56f, 0.80f, 0.56f, th * 0.8f);
            push_l(-0.28f, -0.76f, -0.28f, -0.36f, th * 0.95f);
            push_l(0.32f, -0.20f, 0.32f, 0.20f, th * 0.95f);
            push_l(-0.10f, 0.36f, -0.10f, 0.76f, th * 0.95f);
            break;
        case Icon::ChevronRight:
            push_l(-0.30f, -0.62f, 0.34f, 0.0f, th * 0.88f);
            push_l(0.34f, 0.0f, -0.30f, 0.62f, th * 0.88f);
            break;
        case Icon::ChevronLeft:
            push_l(0.30f, -0.62f, -0.34f, 0.0f, th * 0.88f);
            push_l(-0.34f, 0.0f, 0.30f, 0.62f, th * 0.88f);
            break;
        case Icon::Book:
            push_r(-0.76f, -0.72f, 0.72f, 1.44f, 1.5f, th * 0.8f, Color{0,0,0,0}, col);
            push_r(0.04f, -0.72f, 0.72f, 1.44f, 1.5f, th * 0.8f, Color{0,0,0,0}, col);
            push_l(-0.52f, -0.25f, -0.20f, -0.25f, th * 0.65f);
            push_l(0.22f, -0.25f, 0.54f, -0.25f, th * 0.65f);
            break;
        case Icon::SoundOn:
            push_t(-0.78f, -0.26f, -0.22f, -0.68f, -0.22f, 0.68f);
            push_r(-0.82f, -0.30f, 0.42f, 0.60f, 1.0f, 0.0f, col, Color{0,0,0,0});
            emit_polyline_arc(cmds, cx + 0.05f * s, cy, 0.42f * s, -0.75f, 0.75f, 5, th * 0.82f, col, clip);
            emit_polyline_arc(cmds, cx + 0.05f * s, cy, 0.76f * s, -0.75f, 0.75f, 6, th * 0.82f, col, clip);
            break;
        case Icon::SoundOff:
            push_t(-0.78f, -0.26f, -0.22f, -0.68f, -0.22f, 0.68f);
            push_r(-0.82f, -0.30f, 0.42f, 0.60f, 1.0f, 0.0f, col, Color{0,0,0,0});
            push_l(0.20f, -0.38f, 0.85f, 0.38f, th * 0.88f);
            push_l(0.20f, 0.38f, 0.85f, -0.38f, th * 0.88f);
            break;
        case Icon::Layers:
            push_l(0.0f, -0.82f, 0.88f, -0.32f, th * 0.8f);
            push_l(0.88f, -0.32f, 0.0f, 0.18f, th * 0.8f);
            push_l(0.0f, 0.18f, -0.88f, -0.32f, th * 0.8f);
            push_l(-0.88f, -0.32f, 0.0f, -0.82f, th * 0.8f);
            push_l(-0.88f, 0.22f, 0.0f, 0.72f, th * 0.8f);
            push_l(0.0f, 0.72f, 0.88f, 0.22f, th * 0.8f);
            break;
        case Icon::Split:
            push_l(-0.85f, 0.0f, 0.85f, 0.0f, th * 0.85f);
            push_l(0.0f, -0.78f, 0.0f, -0.20f, th * 0.85f);
            push_l(0.0f, 0.20f, 0.0f, 0.78f, th * 0.85f);
            push_l(-0.26f, -0.52f, 0.0f, -0.80f, th * 0.8f);
            push_l(0.26f, -0.52f, 0.0f, -0.80f, th * 0.8f);
            break;
        case Icon::Pinch:
            push_l(-0.85f, -0.85f, -0.25f, -0.25f, th * 0.85f);
            push_l(-0.25f, -0.25f, -0.62f, -0.25f, th * 0.8f);
            push_l(-0.25f, -0.25f, -0.25f, -0.62f, th * 0.8f);
            push_l(0.85f, 0.85f, 0.25f, 0.25f, th * 0.85f);
            push_l(0.25f, 0.25f, 0.62f, 0.25f, th * 0.8f);
            push_l(0.25f, 0.25f, 0.25f, 0.62f, th * 0.8f);
            break;
        case Icon::ChevronUp:
            push_l(-0.62f, 0.30f, 0.0f, -0.34f, th * 0.88f);
            push_l(0.0f, -0.34f, 0.62f, 0.30f, th * 0.88f);
            break;
        case Icon::ChevronDown:
            push_l(-0.62f, -0.30f, 0.0f, 0.34f, th * 0.88f);
            push_l(0.0f, 0.34f, 0.62f, -0.30f, th * 0.88f);
            break;
    }
}

} // namespace cfire::gfx
