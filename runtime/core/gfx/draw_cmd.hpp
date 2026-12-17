#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace cfire::gfx {

struct Color {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;

    friend constexpr auto operator==(const Color&, const Color&) noexcept -> bool = default;
};

[[nodiscard]] constexpr inline auto rgba(float r, float g, float b, float a = 1.0f) noexcept -> Color {
    return Color{r, g, b, a};
}

[[nodiscard]] constexpr inline auto rgb(float r, float g, float b) noexcept -> Color {
    return Color{r, g, b, 1.0f};
}

[[nodiscard]] constexpr inline auto from_hex(std::uint32_t hex, float a = 1.0f) noexcept -> Color {
    return Color{
        static_cast<float>((hex >> 16) & 0xFFu) / 255.0f,
        static_cast<float>((hex >> 8) & 0xFFu) / 255.0f,
        static_cast<float>(hex & 0xFFu) / 255.0f,
        a
    };
}

enum class Align : std::int32_t {
    Left = 0,
    Center = 1,
    Right = 2
};

enum class FontRole : std::int32_t {
    Sans = 0,
    Mono = 1,
    Bold = 2,
    MonoBold = 3
};

[[nodiscard]] constexpr inline auto font_role_id(FontRole role) noexcept -> std::int32_t {
    const auto r = static_cast<std::int32_t>(role);
    return (r >= 0 && r <= 3) ? r : 0;
}

struct TextMetrics {
    float width = 0.0f;
    float height = 0.0f;
    float ascent = 0.0f;
    float descent = 0.0f;
};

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

enum class CmdKind : std::uint32_t {
    Rect = 0,
    Circle = 1,
    Line = 2,
    Glyph = 3,
    Texture = 4,
    QuadBezier = 5,
    Tri = 6,
    Custom = 7
};

inline constexpr std::uint32_t CMD_FLAG_DASHED = 1u << 0;
inline constexpr std::uint32_t CMD_FLAG_GLOW = 1u << 1;
inline constexpr std::uint32_t CMD_FLAG_CASING = 1u << 2;
inline constexpr std::uint32_t CMD_FLAG_ARROWHEAD = 1u << 3;
inline constexpr std::uint32_t CMD_CADENCE_SHIFT = 8u;
inline constexpr std::uint32_t CMD_CADENCE_MASK = 0xFu << CMD_CADENCE_SHIFT;
inline constexpr std::uint32_t CMD_SLOT_SHIFT = 16u;

[[nodiscard]] constexpr inline auto make_clip(float x, float y, float w, float h) noexcept -> std::array<float, 4> {
    return {x, y, x + w, y + h};
}

inline constexpr std::array<float, 4> kUnclippedBounds{ -1e6f, -1e6f, 1e6f, 1e6f };

// Strictly 96-byte (6 x float4) GPU/CPU shared draw command
struct alignas(16) DrawCmd {
    std::uint32_t kind = 0;
    std::uint32_t flags = 0;
    float extra0 = 0.0f;
    float extra1 = 0.0f;

    float bounds[4]{}; // x, y, w, h in logical points
    float geom[4]{};   // primitive geometry payload
    float clip[4]{-1e6f, -1e6f, 1e6f, 1e6f}; // min_x, min_y, max_x, max_y
    float fill[4]{};   // primary straight-alpha RGBA
    float border[4]{}; // border/secondary RGBA (or QuadBezier params)
};

static_assert(sizeof(DrawCmd) == 96, "DrawCmd must remain exactly 96 bytes for GPU buffer parity");
static_assert(alignof(DrawCmd) == 16, "DrawCmd must remain 16-byte aligned");

[[nodiscard]] inline auto clip_intersects(const DrawCmd& c) noexcept -> bool {
    if (c.bounds[2] <= 0.0f || c.bounds[3] <= 0.0f) return false;
    if (c.clip[2] <= c.clip[0] || c.clip[3] <= c.clip[1]) return false;
    const float bx1 = c.bounds[0] + c.bounds[2];
    const float by1 = c.bounds[1] + c.bounds[3];
    if (bx1 <= c.clip[0] || c.bounds[0] >= c.clip[2]) return false;
    if (by1 <= c.clip[1] || c.bounds[1] >= c.clip[3]) return false;
    return true;
}

inline void assign_color(float (&dst)[4], Color c) noexcept {
    dst[0] = c.r;
    dst[1] = c.g;
    dst[2] = c.b;
    dst[3] = c.a;
}

inline void assign_clip(DrawCmd& cmd, const std::array<float, 4>& clip) noexcept {
    cmd.clip[0] = clip[0];
    cmd.clip[1] = clip[1];
    cmd.clip[2] = clip[2];
    cmd.clip[3] = clip[3];
}

[[nodiscard]] inline auto make_rect_cmd(
    float x, float y, float w, float h,
    float r_tl, float r_tr, float r_br, float r_bl,
    float border_w,
    Color fill_col,
    Color border_col,
    std::uint32_t flags = 0,
    float extra1 = 0.0f,
    const std::array<float, 4>& clip = kUnclippedBounds
) noexcept -> DrawCmd {
    DrawCmd c{};
    c.kind = static_cast<std::uint32_t>(CmdKind::Rect);
    c.flags = flags;
    c.extra0 = border_w;
    c.extra1 = extra1;
    const float pad = ((flags & CMD_FLAG_GLOW) != 0u) ? std::max(0.0f, extra1) : 0.0f;
    c.bounds[0] = x - pad;
    c.bounds[1] = y - pad;
    c.bounds[2] = w + pad * 2.0f;
    c.bounds[3] = h + pad * 2.0f;
    c.geom[0] = r_tl;
    c.geom[1] = r_tr;
    c.geom[2] = r_br;
    c.geom[3] = r_bl;
    assign_clip(c, clip);
    assign_color(c.fill, fill_col);
    assign_color(c.border, border_col);
    return c;
}

[[nodiscard]] inline auto make_circle_cmd(
    float cx, float cy, float radius, float border_w,
    Color fill_col, Color border_col,
    std::uint32_t flags = 0,
    float dash_count = 0.0f,
    float rot_rad = 0.0f,
    const std::array<float, 4>& clip = kUnclippedBounds
) noexcept -> DrawCmd {
    DrawCmd c{};
    c.kind = static_cast<std::uint32_t>(CmdKind::Circle);
    c.flags = flags;
    c.extra0 = dash_count;
    c.extra1 = rot_rad;
    const float pad = 1.5f;
    c.bounds[0] = cx - radius - pad;
    c.bounds[1] = cy - radius - pad;
    c.bounds[2] = (radius + pad) * 2.0f;
    c.bounds[3] = (radius + pad) * 2.0f;
    c.geom[0] = cx;
    c.geom[1] = cy;
    c.geom[2] = radius;
    c.geom[3] = border_w;
    assign_clip(c, clip);
    assign_color(c.fill, fill_col);
    assign_color(c.border, border_col);
    return c;
}

[[nodiscard]] inline auto make_line_cmd(
    float x1, float y1, float x2, float y2,
    float thickness, Color col,
    std::uint32_t flags = 0,
    float extra1 = 0.0f,
    const std::array<float, 4>& clip = kUnclippedBounds
) noexcept -> DrawCmd {
    DrawCmd c{};
    c.kind = static_cast<std::uint32_t>(CmdKind::Line);
    c.flags = flags;
    c.extra0 = thickness;
    c.extra1 = extra1;
    const float glow = ((flags & CMD_FLAG_GLOW) != 0u) ? std::max(0.0f, extra1) : 0.0f;
    const float pad = std::max(thickness, 1.0f) * 0.5f + glow + 3.0f;
    const float min_x = std::min(x1, x2) - pad;
    const float min_y = std::min(y1, y2) - pad;
    const float max_x = std::max(x1, x2) + pad;
    const float max_y = std::max(y1, y2) + pad;
    c.bounds[0] = min_x;
    c.bounds[1] = min_y;
    c.bounds[2] = max_x - min_x;
    c.bounds[3] = max_y - min_y;
    c.geom[0] = x1;
    c.geom[1] = y1;
    c.geom[2] = x2;
    c.geom[3] = y2;
    assign_clip(c, clip);
    assign_color(c.fill, col);
    return c;
}

[[nodiscard]] inline auto make_tri_cmd(
    float x0, float y0, float x1, float y1, float x2, float y2,
    Color col,
    const std::array<float, 4>& clip = kUnclippedBounds
) noexcept -> DrawCmd {
    DrawCmd c{};
    c.kind = static_cast<std::uint32_t>(CmdKind::Tri);
    c.extra0 = x2;
    c.extra1 = y2;
    const float pad = 2.0f;
    const float min_x = std::min({x0, x1, x2}) - pad;
    const float min_y = std::min({y0, y1, y2}) - pad;
    const float max_x = std::max({x0, x1, x2}) + pad;
    const float max_y = std::max({y0, y1, y2}) + pad;
    c.bounds[0] = min_x;
    c.bounds[1] = min_y;
    c.bounds[2] = max_x - min_x;
    c.bounds[3] = max_y - min_y;
    c.geom[0] = x0;
    c.geom[1] = y0;
    c.geom[2] = x1;
    c.geom[3] = y1;
    assign_clip(c, clip);
    assign_color(c.fill, col);
    return c;
}

[[nodiscard]] inline auto make_quad_bezier_cmd(
    float x0, float y0, float cx, float cy, float x1, float y1,
    float thickness, Color col,
    bool dashed = false,
    float glow_r = 0.0f,
    const std::array<float, 4>& clip = kUnclippedBounds
) noexcept -> DrawCmd {
    DrawCmd c{};
    c.kind = static_cast<std::uint32_t>(CmdKind::QuadBezier);
    c.flags = (dashed ? CMD_FLAG_DASHED : 0u) | (glow_r > 0.0f ? CMD_FLAG_GLOW : 0u);
    c.extra0 = x1;
    c.extra1 = y1;
    const float pad = std::max(thickness, 1.4f) * 0.5f + std::max(glow_r, 0.0f) + 3.0f;
    const float min_x = std::min({x0, cx, x1}) - pad;
    const float min_y = std::min({y0, cy, y1}) - pad;
    const float max_x = std::max({x0, cx, x1}) + pad;
    const float max_y = std::max({y0, cy, y1}) + pad;
    c.bounds[0] = min_x;
    c.bounds[1] = min_y;
    c.bounds[2] = max_x - min_x;
    c.bounds[3] = max_y - min_y;
    c.geom[0] = x0;
    c.geom[1] = y0;
    c.geom[2] = cx;
    c.geom[3] = cy;
    assign_clip(c, clip);
    assign_color(c.fill, col);
    c.border[0] = thickness;
    c.border[1] = 8.0f;
    c.border[2] = 5.0f;
    c.border[3] = glow_r;
    return c;
}

[[nodiscard]] inline auto make_glyph_cmd(
    float x, float y, float w, float h,
    float u0, float v0, float u1, float v1,
    Color col,
    const std::array<float, 4>& clip = kUnclippedBounds
) noexcept -> DrawCmd {
    DrawCmd c{};
    c.kind = static_cast<std::uint32_t>(CmdKind::Glyph);
    c.bounds[0] = x;
    c.bounds[1] = y;
    c.bounds[2] = w;
    c.bounds[3] = h;
    c.geom[0] = u0;
    c.geom[1] = v0;
    c.geom[2] = u1;
    c.geom[3] = v1;
    assign_clip(c, clip);
    assign_color(c.fill, col);
    return c;
}

[[nodiscard]] inline auto make_texture_cmd(
    float x, float y, float w, float h,
    std::uint32_t texture_slot,
    float u0 = 0.0f, float v0 = 0.0f, float u1 = 1.0f, float v1 = 1.0f,
    Color tint = Color{1.0f, 1.0f, 1.0f, 1.0f},
    float corner_radius = 0.0f,
    const std::array<float, 4>& clip = kUnclippedBounds
) noexcept -> DrawCmd {
    DrawCmd c{};
    c.kind = static_cast<std::uint32_t>(CmdKind::Texture);
    c.flags = (texture_slot & 0xFFFFu) << CMD_SLOT_SHIFT;
    c.extra0 = corner_radius;
    c.bounds[0] = x;
    c.bounds[1] = y;
    c.bounds[2] = w;
    c.bounds[3] = h;
    c.geom[0] = u0;
    c.geom[1] = v0;
    c.geom[2] = u1;
    c.geom[3] = v1;
    assign_clip(c, clip);
    assign_color(c.fill, tint);
    return c;
}

[[nodiscard]] inline auto make_custom_cmd(
    float x, float y, float w, float h,
    std::uint32_t effect_id,
    Color col, Color border_col,
    float p0_x = 0.0f, float p0_y = 0.0f, float p0_z = 0.0f, float p0_w = 0.0f,
    float p1_x = 0.0f, float p1_y = 0.0f,
    const std::array<float, 4>& clip = kUnclippedBounds
) noexcept -> DrawCmd {
    DrawCmd c{};
    c.kind = static_cast<std::uint32_t>(CmdKind::Custom);
    c.flags = (effect_id & 0xFFFFu) << CMD_SLOT_SHIFT;
    c.extra0 = p1_x;
    c.extra1 = p1_y;
    c.bounds[0] = x;
    c.bounds[1] = y;
    c.bounds[2] = w;
    c.bounds[3] = h;
    c.geom[0] = p0_x;
    c.geom[1] = p0_y;
    c.geom[2] = p0_z;
    c.geom[3] = p0_w;
    assign_clip(c, clip);
    assign_color(c.fill, col);
    assign_color(c.border, border_col);
    return c;
}

} // namespace cfire::gfx
