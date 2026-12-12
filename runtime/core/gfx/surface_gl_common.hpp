#pragma once

#include "draw_cmd.hpp"
#include "font_atlas.hpp"
#include "sdf_cpu.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#if defined(_WIN32)
#include <GL/gl.h>
#elif defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
#include <GLES3/gl3.h>
#endif

namespace cfire::gfx::gl {

#ifndef APIENTRY
#if defined(_WIN32)
#define CFIRE_GL_API __stdcall
#else
#define CFIRE_GL_API
#endif
#else
#define CFIRE_GL_API APIENTRY
#endif

// GL constants missing from Windows GL/gl.h (GL 1.1) or Linux dlopen without GL headers
inline constexpr unsigned int kGL_COLOR_BUFFER_BIT    = 0x00004000u;
inline constexpr unsigned int kGL_TRIANGLES           = 0x0004u;
inline constexpr unsigned int kGL_BLEND               = 0x0BE2u;
inline constexpr unsigned int kGL_SRC_ALPHA           = 0x0302u;
inline constexpr unsigned int kGL_ONE_MINUS_SRC_ALPHA = 0x0303u;
inline constexpr unsigned int kGL_ONE                 = 1u;
inline constexpr unsigned int kGL_UNSIGNED_BYTE       = 0x1401u;
inline constexpr unsigned int kGL_UNSIGNED_INT        = 0x1405u;
inline constexpr unsigned int kGL_FLOAT               = 0x1406u;
inline constexpr unsigned int kGL_TEXTURE_2D          = 0x0DE1u;
inline constexpr unsigned int kGL_TEXTURE0            = 0x84C0u;
inline constexpr unsigned int kGL_TEXTURE1            = 0x84C1u;
inline constexpr unsigned int kGL_TEXTURE_MIN_FILTER  = 0x2801u;
inline constexpr unsigned int kGL_TEXTURE_MAG_FILTER  = 0x2800u;
inline constexpr unsigned int kGL_TEXTURE_WRAP_S      = 0x2802u;
inline constexpr unsigned int kGL_TEXTURE_WRAP_T      = 0x2803u;
inline constexpr unsigned int kGL_LINEAR              = 0x2601u;
inline constexpr unsigned int kGL_CLAMP_TO_EDGE       = 0x812Fu;
inline constexpr unsigned int kGL_UNPACK_ALIGNMENT    = 0x0CF5u;
inline constexpr unsigned int kGL_UNPACK_ROW_LENGTH   = 0x0CF2u;
inline constexpr unsigned int kGL_RED                 = 0x1903u;
inline constexpr unsigned int kGL_R8                  = 0x8229u;
inline constexpr unsigned int kGL_RGBA                = 0x1908u;
inline constexpr unsigned int kGL_RGBA8               = 0x8058u;
inline constexpr unsigned int kGL_ARRAY_BUFFER        = 0x8892u;
inline constexpr unsigned int kGL_STATIC_DRAW         = 0x88E4u;
inline constexpr unsigned int kGL_DYNAMIC_DRAW        = 0x88E8u;
inline constexpr unsigned int kGL_FRAGMENT_SHADER     = 0x8B30u;
inline constexpr unsigned int kGL_VERTEX_SHADER       = 0x8B31u;
inline constexpr unsigned int kGL_COMPILE_STATUS      = 0x8B81u;
inline constexpr unsigned int kGL_LINK_STATUS         = 0x8B82u;

struct GlProcs {
    using PFN_glViewport = void (CFIRE_GL_API*)(int, int, int, int);
    using PFN_glClearColor = void (CFIRE_GL_API*)(float, float, float, float);
    using PFN_glClear = void (CFIRE_GL_API*)(unsigned int);
    using PFN_glEnable = void (CFIRE_GL_API*)(unsigned int);
    using PFN_glBlendFuncSeparate = void (CFIRE_GL_API*)(unsigned int, unsigned int, unsigned int, unsigned int);
    using PFN_glGenTextures = void (CFIRE_GL_API*)(int, unsigned int*);
    using PFN_glDeleteTextures = void (CFIRE_GL_API*)(int, const unsigned int*);
    using PFN_glActiveTexture = void (CFIRE_GL_API*)(unsigned int);
    using PFN_glBindTexture = void (CFIRE_GL_API*)(unsigned int, unsigned int);
    using PFN_glTexParameteri = void (CFIRE_GL_API*)(unsigned int, unsigned int, int);
    using PFN_glPixelStorei = void (CFIRE_GL_API*)(unsigned int, int);
    using PFN_glTexImage2D = void (CFIRE_GL_API*)(unsigned int, int, int, int, int, int, unsigned int, unsigned int, const void*);
    using PFN_glTexSubImage2D = void (CFIRE_GL_API*)(unsigned int, int, int, int, int, int, unsigned int, unsigned int, const void*);
    using PFN_glGenVertexArrays = void (CFIRE_GL_API*)(int, unsigned int*);
    using PFN_glDeleteVertexArrays = void (CFIRE_GL_API*)(int, const unsigned int*);
    using PFN_glBindVertexArray = void (CFIRE_GL_API*)(unsigned int);
    using PFN_glGenBuffers = void (CFIRE_GL_API*)(int, unsigned int*);
    using PFN_glDeleteBuffers = void (CFIRE_GL_API*)(int, const unsigned int*);
    using PFN_glBindBuffer = void (CFIRE_GL_API*)(unsigned int, unsigned int);
    using PFN_glBufferData = void (CFIRE_GL_API*)(unsigned int, std::ptrdiff_t, const void*, unsigned int);
    using PFN_glBufferSubData = void (CFIRE_GL_API*)(unsigned int, std::ptrdiff_t, std::ptrdiff_t, const void*);
    using PFN_glEnableVertexAttribArray = void (CFIRE_GL_API*)(unsigned int);
    using PFN_glVertexAttribPointer = void (CFIRE_GL_API*)(unsigned int, int, unsigned int, unsigned char, int, const void*);
    using PFN_glVertexAttribIPointer = void (CFIRE_GL_API*)(unsigned int, int, unsigned int, int, const void*);
    using PFN_glVertexAttribDivisor = void (CFIRE_GL_API*)(unsigned int, unsigned int);
    using PFN_glCreateShader = unsigned int (CFIRE_GL_API*)(unsigned int);
    using PFN_glDeleteShader = void (CFIRE_GL_API*)(unsigned int);
    using PFN_glShaderSource = void (CFIRE_GL_API*)(unsigned int, int, const char* const*, const int*);
    using PFN_glCompileShader = void (CFIRE_GL_API*)(unsigned int);
    using PFN_glGetShaderiv = void (CFIRE_GL_API*)(unsigned int, unsigned int, int*);
    using PFN_glCreateProgram = unsigned int (CFIRE_GL_API*)();
    using PFN_glDeleteProgram = void (CFIRE_GL_API*)(unsigned int);
    using PFN_glAttachShader = void (CFIRE_GL_API*)(unsigned int, unsigned int);
    using PFN_glLinkProgram = void (CFIRE_GL_API*)(unsigned int);
    using PFN_glGetProgramiv = void (CFIRE_GL_API*)(unsigned int, unsigned int, int*);
    using PFN_glUseProgram = void (CFIRE_GL_API*)(unsigned int);
    using PFN_glGetUniformLocation = int (CFIRE_GL_API*)(unsigned int, const char*);
    using PFN_glUniform1i = void (CFIRE_GL_API*)(int, int);
    using PFN_glUniform1f = void (CFIRE_GL_API*)(int, float);
    using PFN_glUniform2f = void (CFIRE_GL_API*)(int, float, float);
    using PFN_glDrawArraysInstanced = void (CFIRE_GL_API*)(unsigned int, int, int, int);

    PFN_glViewport Viewport = nullptr;
    PFN_glClearColor ClearColor = nullptr;
    PFN_glClear Clear = nullptr;
    PFN_glEnable Enable = nullptr;
    PFN_glBlendFuncSeparate BlendFuncSeparate = nullptr;
    PFN_glGenTextures GenTextures = nullptr;
    PFN_glDeleteTextures DeleteTextures = nullptr;
    PFN_glActiveTexture ActiveTexture = nullptr;
    PFN_glBindTexture BindTexture = nullptr;
    PFN_glTexParameteri TexParameteri = nullptr;
    PFN_glPixelStorei PixelStorei = nullptr;
    PFN_glTexImage2D TexImage2D = nullptr;
    PFN_glTexSubImage2D TexSubImage2D = nullptr;
    PFN_glGenVertexArrays GenVertexArrays = nullptr;
    PFN_glDeleteVertexArrays DeleteVertexArrays = nullptr;
    PFN_glBindVertexArray BindVertexArray = nullptr;
    PFN_glGenBuffers GenBuffers = nullptr;
    PFN_glDeleteBuffers DeleteBuffers = nullptr;
    PFN_glBindBuffer BindBuffer = nullptr;
    PFN_glBufferData BufferData = nullptr;
    PFN_glBufferSubData BufferSubData = nullptr;
    PFN_glEnableVertexAttribArray EnableVertexAttribArray = nullptr;
    PFN_glVertexAttribPointer VertexAttribPointer = nullptr;
    PFN_glVertexAttribIPointer VertexAttribIPointer = nullptr;
    PFN_glVertexAttribDivisor VertexAttribDivisor = nullptr;
    PFN_glCreateShader CreateShader = nullptr;
    PFN_glDeleteShader DeleteShader = nullptr;
    PFN_glShaderSource ShaderSource = nullptr;
    PFN_glCompileShader CompileShader = nullptr;
    PFN_glGetShaderiv GetShaderiv = nullptr;
    PFN_glCreateProgram CreateProgram = nullptr;
    PFN_glDeleteProgram DeleteProgram = nullptr;
    PFN_glAttachShader AttachShader = nullptr;
    PFN_glLinkProgram LinkProgram = nullptr;
    PFN_glGetProgramiv GetProgramiv = nullptr;
    PFN_glUseProgram UseProgram = nullptr;
    PFN_glGetUniformLocation GetUniformLocation = nullptr;
    PFN_glUniform1i Uniform1i = nullptr;
    PFN_glUniform1f Uniform1f = nullptr;
    PFN_glUniform2f Uniform2f = nullptr;
    PFN_glDrawArraysInstanced DrawArraysInstanced = nullptr;

    [[nodiscard]] auto valid() const noexcept -> bool {
        return Viewport && ClearColor && Clear && Enable && BlendFuncSeparate &&
               GenTextures && BindTexture && TexImage2D && TexSubImage2D &&
               GenVertexArrays && BindVertexArray && GenBuffers && BindBuffer &&
               BufferData && EnableVertexAttribArray && VertexAttribPointer &&
               VertexAttribIPointer && VertexAttribDivisor && CreateShader &&
               CompileShader && CreateProgram && LinkProgram && UseProgram &&
               GetUniformLocation && Uniform1i && Uniform1f && Uniform2f &&
               DrawArraysInstanced;
    }
};

#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
inline auto load_emscripten_gl_procs() noexcept -> GlProcs {
    GlProcs g{};
    g.Viewport = ::glViewport;
    g.ClearColor = ::glClearColor;
    g.Clear = ::glClear;
    g.Enable = ::glEnable;
    g.BlendFuncSeparate = ::glBlendFuncSeparate;
    g.GenTextures = ::glGenTextures;
    g.DeleteTextures = ::glDeleteTextures;
    g.ActiveTexture = ::glActiveTexture;
    g.BindTexture = ::glBindTexture;
    g.TexParameteri = ::glTexParameteri;
    g.PixelStorei = ::glPixelStorei;
    g.TexImage2D = ::glTexImage2D;
    g.TexSubImage2D = ::glTexSubImage2D;
    g.GenVertexArrays = ::glGenVertexArrays;
    g.DeleteVertexArrays = ::glDeleteVertexArrays;
    g.BindVertexArray = ::glBindVertexArray;
    g.GenBuffers = ::glGenBuffers;
    g.DeleteBuffers = ::glDeleteBuffers;
    g.BindBuffer = ::glBindBuffer;
    g.BufferData = ::glBufferData;
    g.BufferSubData = ::glBufferSubData;
    g.EnableVertexAttribArray = ::glEnableVertexAttribArray;
    g.VertexAttribPointer = ::glVertexAttribPointer;
    g.VertexAttribIPointer = ::glVertexAttribIPointer;
    g.VertexAttribDivisor = ::glVertexAttribDivisor;
    g.CreateShader = ::glCreateShader;
    g.DeleteShader = ::glDeleteShader;
    g.ShaderSource = ::glShaderSource;
    g.CompileShader = ::glCompileShader;
    g.GetShaderiv = ::glGetShaderiv;
    g.CreateProgram = ::glCreateProgram;
    g.DeleteProgram = ::glDeleteProgram;
    g.AttachShader = ::glAttachShader;
    g.LinkProgram = ::glLinkProgram;
    g.GetProgramiv = ::glGetProgramiv;
    g.UseProgram = ::glUseProgram;
    g.GetUniformLocation = ::glGetUniformLocation;
    g.Uniform1i = ::glUniform1i;
    g.Uniform1f = ::glUniform1f;
    g.Uniform2f = ::glUniform2f;
    g.DrawArraysInstanced = ::glDrawArraysInstanced;
    return g;
}
#endif

namespace shaders {

inline constexpr const char* kGlslHeader =
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    "#version 300 es\nprecision highp float;\nprecision highp int;\n";
#else
    "#version 330 core\n";
#endif

inline constexpr const char* kVertexBody = R"GLSL(
layout(location = 0) in vec2 a_corner;
layout(location = 1) in uvec2 a_meta;
layout(location = 2) in vec2 a_extra;
layout(location = 3) in vec4 a_bounds;
layout(location = 4) in vec4 a_geom;
layout(location = 5) in vec4 a_clip;
layout(location = 6) in vec4 a_fill;
layout(location = 7) in vec4 a_border;

uniform vec2 u_viewport_pt;

flat out uvec2 v_meta;
flat out vec2 v_extra;
flat out vec4 v_bounds;
flat out vec4 v_geom;
flat out vec4 v_fill;
flat out vec4 v_border;
flat out vec2 v_size_pt;
out vec2 v_uv;

void main() {
    vec2 raw_pt = a_bounds.xy + a_corner * a_bounds.zw;
    vec2 clipped_pt = clamp(raw_pt, a_clip.xy, a_clip.zw);
    vec2 adj_corner = (clipped_pt - a_bounds.xy) / max(a_bounds.zw, vec2(1e-5));

    vec2 ndc = (clipped_pt / max(u_viewport_pt, vec2(1.0))) * 2.0 - 1.0;
    ndc.y = -ndc.y;

    gl_Position = vec4(ndc, 0.0, 1.0);
    v_meta = a_meta;
    v_extra = a_extra;
    v_bounds = a_bounds;
    v_geom = a_geom;
    v_fill = a_fill;
    v_border = a_border;
    v_size_pt = max(a_bounds.zw, vec2(1e-4));
    v_uv = mix(a_geom.xy, a_geom.zw, adj_corner);
}
)GLSL";

inline constexpr const char* kFastFragmentBody = R"GLSL(
flat in uvec2 v_meta;
flat in vec2 v_extra;
flat in vec4 v_bounds;
flat in vec4 v_geom;
flat in vec4 v_fill;
flat in vec4 v_border;
flat in vec2 v_size_pt;
in vec2 v_uv;

uniform vec2 u_viewport_pt;
uniform float u_dpi_scale;
uniform sampler2D u_atlas;
uniform sampler2D u_tex;

out vec4 o_color;

vec4 over_straight(vec4 dst, vec4 src) {
    if (src.a <= 0.0005) return dst;
    float out_a = src.a + dst.a * (1.0 - src.a);
    if (out_a <= 1e-5) return vec4(0.0);
    float inv_a = 1.0 / out_a;
    float da = dst.a * (1.0 - src.a);
    return vec4((src.rgb * src.a + dst.rgb * da) * inv_a, out_a);
}

float sd_rounded_box(vec2 p, vec2 b, float r) {
    float rad = clamp(r, 0.0, min(b.x, b.y));
    vec2 q = abs(p) - b + rad;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - rad;
}

void main() {
    float aa = 0.75 / max(u_dpi_scale, 1.0);
    vec2 world_pt = vec2(gl_FragCoord.x / max(u_dpi_scale, 1.0),
                         u_viewport_pt.y - gl_FragCoord.y / max(u_dpi_scale, 1.0));
    vec2 local_pt = world_pt - v_bounds.xy;

    if (v_meta.x == 3u) {
        float alpha = texture(u_atlas, v_uv).r;
        o_color = vec4(v_fill.rgb, v_fill.a * alpha);
        return;
    }

    if (v_meta.x == 4u) {
        vec4 tex_c = texture(u_tex, v_uv);
        float mask_a = 1.0;
        if (v_extra.x > 0.0) {
            vec2 half_b = v_size_pt * 0.5;
            float d = sd_rounded_box(local_pt - half_b, half_b, v_extra.x);
            mask_a = 1.0 - smoothstep(-aa, aa, d);
        }
        o_color = vec4(tex_c.rgb * v_fill.rgb, tex_c.a * v_fill.a * mask_a);
        return;
    }

    if (v_meta.x == 1u) {
        vec2 p = world_pt - v_geom.xy;
        float rad = v_geom.z;
        float bw = v_geom.w;
        float d = length(p) - rad;
        float fill_a = 1.0 - smoothstep(-aa, aa, d);
        vec4 out_col = vec4(v_fill.rgb, v_fill.a * fill_a);
        if (bw > 0.0 && v_border.a > 0.001) {
            float b_a = (1.0 - smoothstep(-aa, aa, d)) * smoothstep(-bw - aa, -bw + aa, d);
            if ((v_meta.y & 1u) != 0u) {
                float count = v_extra.x > 0.5 ? v_extra.x : 8.0;
                float ang = atan(p.y, p.x) + v_extra.y;
                float two_pi = 6.28318530718;
                float cyc = mod((ang + two_pi * 2.0) * count / two_pi, 1.0);
                if (cyc > 0.60) b_a *= 0.2;
            }
            vec4 b_col = vec4(v_border.rgb, v_border.a * b_a);
            out_col = over_straight(out_col, b_col);
        }
        o_color = out_col;
        return;
    }

    // Rect
    vec2 half_b = v_size_pt * 0.5;
    vec2 p = local_pt - half_b;
    float r = (p.y < 0.0) ? ((p.x < 0.0) ? v_geom.x : v_geom.y)
                          : ((p.x < 0.0) ? v_geom.w : v_geom.z);

    if ((v_meta.y & 2u) != 0u) {
        float spread = max(v_extra.y, 1.0);
        vec2 inner_hb = max(vec2(0.5), half_b - spread);
        float d = sd_rounded_box(p, inner_hb, r);
        float glow = (d <= 0.0) ? 1.0 : exp(-d * (2.6 / spread));
        float fade = 1.0 - smoothstep(spread * 0.7, spread, d);
        o_color = vec4(v_fill.rgb, v_fill.a * glow * fade);
        return;
    }

    float d = sd_rounded_box(p, half_b, r);
    float fill_a = 1.0 - smoothstep(-aa, aa, d);
    vec4 out_col = vec4(v_fill.rgb, v_fill.a * fill_a);
    if (v_extra.x > 0.0 && v_border.a > 0.001) {
        float b_a = (1.0 - smoothstep(-aa, aa, d)) * smoothstep(-v_extra.x - aa, -v_extra.x + aa, d);
        if ((v_meta.y & 1u) != 0u) {
            float dash_cyc = v_extra.y > 0.5 ? v_extra.y : 8.0;
            float perim = mod(abs(p.x) + abs(p.y), dash_cyc);
            if (perim > dash_cyc * 0.575) b_a = 0.0;
        }
        vec4 b_col = vec4(v_border.rgb, v_border.a * b_a);
        out_col = over_straight(out_col, b_col);
    }
    o_color = out_col;
}
)GLSL";

inline constexpr const char* kRichFragmentBody = R"GLSL(
flat in uvec2 v_meta;
flat in vec2 v_extra;
flat in vec4 v_bounds;
flat in vec4 v_geom;
flat in vec4 v_fill;
flat in vec4 v_border;
flat in vec2 v_size_pt;
in vec2 v_uv;

uniform vec2 u_viewport_pt;
uniform float u_dpi_scale;

out vec4 o_color;

float sd_segment_h(vec2 p, vec2 a, vec2 b, out float out_h) {
    vec2 pa = p - a;
    vec2 ba = b - a;
    float len2 = max(dot(ba, ba), 1e-5);
    out_h = clamp(dot(pa, ba) / len2, 0.0, 1.0);
    return length(pa - ba * out_h);
}

float sd_segment(vec2 p, vec2 a, vec2 b) {
    float dummy = 0.0;
    return sd_segment_h(p, a, b, dummy);
}

float sd_triangle(vec2 p, vec2 p0, vec2 p1, vec2 p2) {
    vec2 e0 = p1 - p0;
    vec2 e1 = p2 - p1;
    vec2 e2 = p0 - p2;
    vec2 v0 = p - p0;
    vec2 v1 = p - p1;
    vec2 v2 = p - p2;

    vec2 pq0 = v0 - e0 * clamp(dot(v0, e0) / max(dot(e0, e0), 1e-6), 0.0, 1.0);
    vec2 pq1 = v1 - e1 * clamp(dot(v1, e1) / max(dot(e1, e1), 1e-6), 0.0, 1.0);
    vec2 pq2 = v2 - e2 * clamp(dot(v2, e2) / max(dot(e2, e2), 1e-6), 0.0, 1.0);

    float s = ((e0.x * e2.y - e0.y * e2.x) >= 0.0) ? 1.0 : -1.0;
    float dx = min(min(dot(pq0, pq0), dot(pq1, pq1)), dot(pq2, pq2));
    float dy = min(min(s * (v0.x * e0.y - v0.y * e0.x),
                       s * (v1.x * e1.y - v1.y * e1.x)),
                       s * (v2.x * e2.y - v2.y * e2.x));
    return -sqrt(dx) * ((dy >= 0.0) ? 1.0 : -1.0);
}

void main() {
    float aa = 0.75 / max(u_dpi_scale, 1.0);
    vec2 world_pt = vec2(gl_FragCoord.x / max(u_dpi_scale, 1.0),
                         u_viewport_pt.y - gl_FragCoord.y / max(u_dpi_scale, 1.0));

    if (v_meta.x == 6u) {
        float d = sd_triangle(world_pt, v_geom.xy, v_geom.zw, v_extra);
        float a = 1.0 - smoothstep(-aa, aa, d);
        o_color = vec4(v_fill.rgb, v_fill.a * a);
        return;
    }

    if (v_meta.x == 5u) {
        vec2 p0 = v_geom.xy;
        vec2 pc = v_geom.zw;
        vec2 p1 = v_extra;
        float min_d = 1e6;
        float best_t = 0.0;
        vec2 prev = p0;
        for (int i = 1; i <= 20; ++i) {
            float t = float(i) / 20.0;
            float omt = 1.0 - t;
            vec2 cur = omt * omt * p0 + 2.0 * omt * t * pc + t * t * p1;
            float sd = sd_segment(world_pt, prev, cur);
            if (sd < min_d) {
                min_d = sd;
                best_t = t;
            }
            prev = cur;
        }
        float half_w = max(v_border.x, 1.4) * 0.5;
        float arc_a = 1.0 - smoothstep(-aa, aa, min_d - half_w);
        if ((v_meta.y & 1u) != 0u) {
            float cyc = mod(best_t * 14.0, 1.0);
            if (cyc > 0.58) arc_a = 0.0;
        }
        o_color = vec4(v_fill.rgb, v_fill.a * arc_a);
        return;
    }

    // Line
    float h = 0.0;
    float dist = sd_segment_h(world_pt, v_geom.xy, v_geom.zw, h);
    float seg_len = length(v_geom.zw - v_geom.xy);
    float along = h * seg_len;
    float half_w = max(v_extra.x, 0.8) * 0.5;
    uint cad = (v_meta.y >> 8u) & 0xFu;
    if ((v_meta.y & 1u) != 0u && cad == 0u) cad = 1u;

    float dash_mask = 1.0;
    if (cad == 1u) {
        float dash_cyc = (v_extra.y > 0.5 && ((v_meta.y & 2u) == 0u)) ? v_extra.y : 8.0;
        if (mod(along, dash_cyc) > dash_cyc * 0.56) dash_mask = 0.0;
    } else if (cad == 2u) {
        if (mod(along, 16.0) > 10.5) dash_mask = 0.25;
    } else if (cad == 3u) {
        if (mod(along, 9.0) > 5.0) dash_mask = 0.25;
    } else if (cad == 4u) {
        float rail = abs(dist - (half_w + 2.0));
        float rail_a = 1.0 - smoothstep(0.5, 1.3, rail);
        dash_mask = max(0.35, rail_a);
    } else if (cad == 5u) {
        float cyc = mod(along, 16.0);
        if ((cyc > 7.5 && cyc < 10.0) || cyc > 13.0) dash_mask = 0.25;
    }

    float core_a = (1.0 - smoothstep(half_w - aa, half_w + aa, dist)) * dash_mask;
    if ((v_meta.y & 2u) != 0u) {
        float bloom_r = max(v_extra.y, 4.0);
        float inner_hot = (1.0 - smoothstep(half_w * 0.35 - aa, half_w * 0.35 + aa, dist)) * dash_mask;
        float halo_a = exp(-max(dist - half_w, 0.0) * (2.6 / bloom_r)) * 0.42 * dash_mask;
        float out_a = max(core_a, halo_a);
        vec3 glow_rgb = mix(v_fill.rgb, vec3(1.0), inner_hot * 0.45);
        if ((v_meta.y & 4u) != 0u) {
            float case_hw = half_w + 2.2;
            float casing_a = (1.0 - smoothstep(case_hw - aa, case_hw + aa, dist)) * (1.0 - core_a);
            if (casing_a > out_a * 0.6) {
                vec3 prussian = vec3(0.0431, 0.0863, 0.1686);
                glow_rgb = mix(prussian, glow_rgb, clamp(out_a / max(casing_a, 0.001), 0.0, 1.0));
                out_a = max(out_a, casing_a * 0.92);
            }
        }
        o_color = vec4(glow_rgb, v_fill.a * out_a);
        return;
    }
    o_color = vec4(v_fill.rgb, v_fill.a * core_a);
}
)GLSL";

inline constexpr const char* kCustomFragmentPrefix = R"GLSL(
flat in uvec2 v_meta;
flat in vec2 v_extra;
flat in vec4 v_bounds;
flat in vec4 v_geom;
flat in vec4 v_fill;
flat in vec4 v_border;
flat in vec2 v_size_pt;
in vec2 v_uv;

uniform vec2 u_viewport_pt;
uniform float u_dpi_scale;
uniform float u_time_sec;

out vec4 o_color;
)GLSL";

inline constexpr const char* kCustomFragmentSuffix = R"GLSL(
void main() {
    float aa = 0.75 / max(u_dpi_scale, 1.0);
    vec2 world_pt = vec2(gl_FragCoord.x / max(u_dpi_scale, 1.0),
                         u_viewport_pt.y - gl_FragCoord.y / max(u_dpi_scale, 1.0));
    vec2 local_pt = world_pt - v_bounds.xy;
    vec4 p1 = vec4(v_extra, float((v_meta.y >> 16u) & 0xFFFFu), float(v_meta.y & 0xFFFFu));
    o_color = cfire_custom_effect(local_pt, v_size_pt, v_fill, v_border, v_geom, p1, u_time_sec, aa);
}
)GLSL";

} // namespace shaders

struct GlRenderer {
    GlProcs gl{};
    unsigned int vao = 0;
    unsigned int quad_vbo = 0;
    unsigned int inst_vbo = 0;
    std::size_t inst_cap_bytes = 0;

    unsigned int fast_prog = 0;
    unsigned int rich_prog = 0;
    int fast_u_vp = -1, fast_u_dpi = -1, fast_u_atlas = -1, fast_u_tex = -1;
    int rich_u_vp = -1, rich_u_dpi = -1;

    unsigned int atlas_tex = 0;
    std::int32_t atlas_sz = 0;
    unsigned int fallback_tex = 0;

    struct GlTex {
        unsigned int id = 0;
        std::int32_t w = 0;
        std::int32_t h = 0;
    };
    std::unordered_map<std::int32_t, GlTex> textures{};

    struct CustomProg {
        unsigned int prog = 0;
        int u_vp = -1, u_dpi = -1, u_time = -1;
    };
    std::unordered_map<std::uint32_t, CustomProg> custom_progs{};
    std::unordered_set<std::uint32_t> custom_failed{};

    [[nodiscard]] auto compile_program(const char* frag_src_full) -> unsigned int {
        std::string vs_full = std::string(shaders::kGlslHeader) + shaders::kVertexBody;
        const char* vs_p = vs_full.c_str();
        unsigned int vs = gl.CreateShader(kGL_VERTEX_SHADER);
        gl.ShaderSource(vs, 1, &vs_p, nullptr);
        gl.CompileShader(vs);
        int ok = 0;
        gl.GetShaderiv(vs, kGL_COMPILE_STATUS, &ok);
        if (!ok) {
            gl.DeleteShader(vs);
            return 0;
        }

        unsigned int fs = gl.CreateShader(kGL_FRAGMENT_SHADER);
        gl.ShaderSource(fs, 1, &frag_src_full, nullptr);
        gl.CompileShader(fs);
        ok = 0;
        gl.GetShaderiv(fs, kGL_COMPILE_STATUS, &ok);
        if (!ok) {
            gl.DeleteShader(vs);
            gl.DeleteShader(fs);
            return 0;
        }

        unsigned int prog = gl.CreateProgram();
        gl.AttachShader(prog, vs);
        gl.AttachShader(prog, fs);
        gl.LinkProgram(prog);
        gl.DeleteShader(vs);
        gl.DeleteShader(fs);
        ok = 0;
        gl.GetProgramiv(prog, kGL_LINK_STATUS, &ok);
        if (!ok) {
            gl.DeleteProgram(prog);
            return 0;
        }
        return prog;
    }

    auto init(GlProcs procs) -> bool {
        if (!procs.valid()) return false;
        gl = procs;

        std::string fast_fs = std::string(shaders::kGlslHeader) + shaders::kFastFragmentBody;
        std::string rich_fs = std::string(shaders::kGlslHeader) + shaders::kRichFragmentBody;
        fast_prog = compile_program(fast_fs.c_str());
        rich_prog = compile_program(rich_fs.c_str());
        if (!fast_prog || !rich_prog) return false;

        fast_u_vp = gl.GetUniformLocation(fast_prog, "u_viewport_pt");
        fast_u_dpi = gl.GetUniformLocation(fast_prog, "u_dpi_scale");
        fast_u_atlas = gl.GetUniformLocation(fast_prog, "u_atlas");
        fast_u_tex = gl.GetUniformLocation(fast_prog, "u_tex");
        rich_u_vp = gl.GetUniformLocation(rich_prog, "u_viewport_pt");
        rich_u_dpi = gl.GetUniformLocation(rich_prog, "u_dpi_scale");

        gl.GenVertexArrays(1, &vao);
        gl.BindVertexArray(vao);

        static constexpr float kQuadVerts[12] = {
            0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f,
            1.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f
        };
        gl.GenBuffers(1, &quad_vbo);
        gl.BindBuffer(kGL_ARRAY_BUFFER, quad_vbo);
        gl.BufferData(kGL_ARRAY_BUFFER, sizeof(kQuadVerts), kQuadVerts, kGL_STATIC_DRAW);
        gl.EnableVertexAttribArray(0);
        gl.VertexAttribPointer(0, 2, kGL_FLOAT, 0, sizeof(float) * 2, nullptr);

        gl.GenBuffers(1, &inst_vbo);
        gl.BindBuffer(kGL_ARRAY_BUFFER, inst_vbo);
        inst_cap_bytes = sizeof(DrawCmd) * 256;
        gl.BufferData(kGL_ARRAY_BUFFER, static_cast<std::ptrdiff_t>(inst_cap_bytes), nullptr, kGL_DYNAMIC_DRAW);
        bind_instance_offset(0);

        // 1x1 fallback textures
        static constexpr std::uint8_t kZero4[4] = {0, 0, 0, 0};
        gl.GenTextures(1, &fallback_tex);
        gl.BindTexture(kGL_TEXTURE_2D, fallback_tex);
        gl.TexParameteri(kGL_TEXTURE_2D, kGL_TEXTURE_MIN_FILTER, static_cast<int>(kGL_LINEAR));
        gl.TexParameteri(kGL_TEXTURE_2D, kGL_TEXTURE_MAG_FILTER, static_cast<int>(kGL_LINEAR));
        gl.TexParameteri(kGL_TEXTURE_2D, kGL_TEXTURE_WRAP_S, static_cast<int>(kGL_CLAMP_TO_EDGE));
        gl.TexParameteri(kGL_TEXTURE_2D, kGL_TEXTURE_WRAP_T, static_cast<int>(kGL_CLAMP_TO_EDGE));
        gl.TexImage2D(kGL_TEXTURE_2D, 0, static_cast<int>(kGL_RGBA8), 1, 1, 0, kGL_RGBA, kGL_UNSIGNED_BYTE, kZero4);

        gl.Enable(kGL_BLEND);
        gl.BlendFuncSeparate(kGL_SRC_ALPHA, kGL_ONE_MINUS_SRC_ALPHA, kGL_ONE, kGL_ONE_MINUS_SRC_ALPHA);
        return true;
    }

    void bind_instance_offset(std::size_t byte_off) const noexcept {
        constexpr int stride = static_cast<int>(sizeof(DrawCmd));
        auto ptr_at = [byte_off](std::size_t field_off) -> const void* {
            return reinterpret_cast<const void*>(byte_off + field_off);
        };
        gl.BindBuffer(kGL_ARRAY_BUFFER, inst_vbo);
        gl.EnableVertexAttribArray(1);
        gl.VertexAttribIPointer(1, 2, kGL_UNSIGNED_INT, stride, ptr_at(offsetof(DrawCmd, kind)));
        gl.VertexAttribDivisor(1, 1);
        gl.EnableVertexAttribArray(2);
        gl.VertexAttribPointer(2, 2, kGL_FLOAT, 0, stride, ptr_at(offsetof(DrawCmd, extra0)));
        gl.VertexAttribDivisor(2, 1);
        gl.EnableVertexAttribArray(3);
        gl.VertexAttribPointer(3, 4, kGL_FLOAT, 0, stride, ptr_at(offsetof(DrawCmd, bounds)));
        gl.VertexAttribDivisor(3, 1);
        gl.EnableVertexAttribArray(4);
        gl.VertexAttribPointer(4, 4, kGL_FLOAT, 0, stride, ptr_at(offsetof(DrawCmd, geom)));
        gl.VertexAttribDivisor(4, 1);
        gl.EnableVertexAttribArray(5);
        gl.VertexAttribPointer(5, 4, kGL_FLOAT, 0, stride, ptr_at(offsetof(DrawCmd, clip)));
        gl.VertexAttribDivisor(5, 1);
        gl.EnableVertexAttribArray(6);
        gl.VertexAttribPointer(6, 4, kGL_FLOAT, 0, stride, ptr_at(offsetof(DrawCmd, fill)));
        gl.VertexAttribDivisor(6, 1);
        gl.EnableVertexAttribArray(7);
        gl.VertexAttribPointer(7, 4, kGL_FLOAT, 0, stride, ptr_at(offsetof(DrawCmd, border)));
        gl.VertexAttribDivisor(7, 1);
    }

    void sync_atlas(FontAtlas& atlas) {
        atlas.ensure_default_slot();
        if (atlas.pixels.empty() || atlas.atlas_size <= 0) return;

        bool need_new = (atlas_tex == 0) || (atlas_sz != atlas.atlas_size) || atlas.reallocated;
        gl.PixelStorei(kGL_UNPACK_ALIGNMENT, 1);
        if (need_new) {
            if (!atlas_tex) gl.GenTextures(1, &atlas_tex);
            gl.BindTexture(kGL_TEXTURE_2D, atlas_tex);
            gl.TexParameteri(kGL_TEXTURE_2D, kGL_TEXTURE_MIN_FILTER, static_cast<int>(kGL_LINEAR));
            gl.TexParameteri(kGL_TEXTURE_2D, kGL_TEXTURE_MAG_FILTER, static_cast<int>(kGL_LINEAR));
            gl.TexParameteri(kGL_TEXTURE_2D, kGL_TEXTURE_WRAP_S, static_cast<int>(kGL_CLAMP_TO_EDGE));
            gl.TexParameteri(kGL_TEXTURE_2D, kGL_TEXTURE_WRAP_T, static_cast<int>(kGL_CLAMP_TO_EDGE));
            gl.TexImage2D(kGL_TEXTURE_2D, 0, static_cast<int>(kGL_R8), atlas.atlas_size, atlas.atlas_size,
                          0, kGL_RED, kGL_UNSIGNED_BYTE, atlas.pixels.data());
            atlas_sz = atlas.atlas_size;
        } else if (atlas.dirty) {
            int cx0 = std::clamp(atlas.dirty_x0, 0, atlas.atlas_size - 1);
            int cy0 = std::clamp(atlas.dirty_y0, 0, atlas.atlas_size - 1);
            int cw = std::clamp(atlas.dirty_x1 - cx0, 1, atlas.atlas_size - cx0);
            int ch = std::clamp(atlas.dirty_y1 - cy0, 1, atlas.atlas_size - cy0);
            gl.BindTexture(kGL_TEXTURE_2D, atlas_tex);
            gl.PixelStorei(kGL_UNPACK_ROW_LENGTH, atlas.atlas_size);
            const std::uint8_t* ptr = atlas.pixels.data() + static_cast<std::size_t>(cy0 * atlas.atlas_size + cx0);
            gl.TexSubImage2D(kGL_TEXTURE_2D, 0, cx0, cy0, cw, ch, kGL_RED, kGL_UNSIGNED_BYTE, ptr);
            gl.PixelStorei(kGL_UNPACK_ROW_LENGTH, 0);
        }
        atlas.clear_dirty();
    }

    auto ensure_texture(std::int32_t slot, std::int32_t w, std::int32_t h, const std::uint8_t* px) -> unsigned int {
        if (!px || w <= 0 || h <= 0) return fallback_tex;
        auto it = textures.find(slot);
        if (it != textures.end() && it->second.id != 0 && it->second.w == w && it->second.h == h) {
            return it->second.id;
        }
        unsigned int id = (it != textures.end() && it->second.id != 0) ? it->second.id : 0u;
        if (id == 0u) gl.GenTextures(1, &id);
        gl.BindTexture(kGL_TEXTURE_2D, id);
        gl.TexParameteri(kGL_TEXTURE_2D, kGL_TEXTURE_MIN_FILTER, static_cast<int>(kGL_LINEAR));
        gl.TexParameteri(kGL_TEXTURE_2D, kGL_TEXTURE_MAG_FILTER, static_cast<int>(kGL_LINEAR));
        gl.TexParameteri(kGL_TEXTURE_2D, kGL_TEXTURE_WRAP_S, static_cast<int>(kGL_CLAMP_TO_EDGE));
        gl.TexParameteri(kGL_TEXTURE_2D, kGL_TEXTURE_WRAP_T, static_cast<int>(kGL_CLAMP_TO_EDGE));
        gl.PixelStorei(kGL_UNPACK_ALIGNMENT, 1);
        gl.TexImage2D(kGL_TEXTURE_2D, 0, static_cast<int>(kGL_RGBA8), w, h, 0, kGL_RGBA, kGL_UNSIGNED_BYTE, px);
        textures[slot] = GlTex{id, w, h};
        return id;
    }

    void free_texture(std::int32_t slot) {
        auto it = textures.find(slot);
        if (it != textures.end()) {
            if (it->second.id != 0 && gl.DeleteTextures) gl.DeleteTextures(1, &it->second.id);
            textures.erase(it);
        }
    }

    auto get_custom_prog(std::uint32_t eff_id, const std::string& glsl_src) -> const CustomProg* {
        if (auto it = custom_progs.find(eff_id); it != custom_progs.end()) {
            return &it->second;
        }
        if (glsl_src.empty() || custom_failed.contains(eff_id)) return nullptr;
        std::string full = std::string(shaders::kGlslHeader) + shaders::kCustomFragmentPrefix + glsl_src + shaders::kCustomFragmentSuffix;
        unsigned int p = compile_program(full.c_str());
        if (!p) {
            custom_failed.insert(eff_id);
            return nullptr;
        }
        CustomProg cp{
            p,
            gl.GetUniformLocation(p, "u_viewport_pt"),
            gl.GetUniformLocation(p, "u_dpi_scale"),
            gl.GetUniformLocation(p, "u_time_sec")
        };
        auto [ins, _] = custom_progs.emplace(eff_id, cp);
        return &ins->second;
    }

    template <typename LookupTexFn, typename LookupCustomFn>
    void render_frame(
        float vp_w, float vp_h, float dpi_scale, float time_sec,
        Color clear_col, std::span<const DrawCmd> cmds,
        LookupTexFn&& lookup_tex, LookupCustomFn&& lookup_custom
    ) {
        const float safe_dpi = std::max(dpi_scale, 0.5f);
        const int fb_w = std::max(1, static_cast<int>(vp_w * safe_dpi + 0.5f));
        const int fb_h = std::max(1, static_cast<int>(vp_h * safe_dpi + 0.5f));
        gl.Viewport(0, 0, fb_w, fb_h);
        gl.ClearColor(clear_col.r, clear_col.g, clear_col.b, clear_col.a);
        gl.Clear(kGL_COLOR_BUFFER_BIT);
        if (cmds.empty()) return;

        gl.BindVertexArray(vao);
        gl.BindBuffer(kGL_ARRAY_BUFFER, inst_vbo);
        const std::size_t need_bytes = cmds.size() * sizeof(DrawCmd);
        if (need_bytes > inst_cap_bytes) {
            inst_cap_bytes = std::max(need_bytes, inst_cap_bytes * 2);
            gl.BufferData(kGL_ARRAY_BUFFER, static_cast<std::ptrdiff_t>(inst_cap_bytes), cmds.data(), kGL_DYNAMIC_DRAW);
        } else {
            gl.BufferSubData(kGL_ARRAY_BUFFER, 0, static_cast<std::ptrdiff_t>(need_bytes), cmds.data());
        }

        auto is_rich = [](const DrawCmd& c) noexcept -> bool {
            return c.kind == 2u || c.kind == 5u || c.kind == 6u;
        };

        std::size_t idx = 0;
        while (idx < cmds.size()) {
            const DrawCmd& head = cmds[idx];
            if (head.kind == 7u) {
                std::uint32_t eff_id = (head.flags >> CMD_SLOT_SHIFT) & 0xFFFFu;
                std::string glsl_src = lookup_custom(eff_id);
                if (const CustomProg* cp = get_custom_prog(eff_id, glsl_src)) {
                    gl.UseProgram(cp->prog);
                    gl.Uniform2f(cp->u_vp, std::max(vp_w, 1.0f), std::max(vp_h, 1.0f));
                    gl.Uniform1f(cp->u_dpi, safe_dpi);
                    if (cp->u_time >= 0) gl.Uniform1f(cp->u_time, time_sec);
                } else {
                    gl.UseProgram(fast_prog);
                    gl.Uniform2f(fast_u_vp, std::max(vp_w, 1.0f), std::max(vp_h, 1.0f));
                    gl.Uniform1f(fast_u_dpi, safe_dpi);
                }
                bind_instance_offset(idx * sizeof(DrawCmd));
                gl.DrawArraysInstanced(kGL_TRIANGLES, 0, 6, 1);
                ++idx;
            } else if (is_rich(head)) {
                std::size_t end = idx + 1;
                while (end < cmds.size() && is_rich(cmds[end])) ++end;
                gl.UseProgram(rich_prog);
                gl.Uniform2f(rich_u_vp, std::max(vp_w, 1.0f), std::max(vp_h, 1.0f));
                gl.Uniform1f(rich_u_dpi, safe_dpi);
                bind_instance_offset(idx * sizeof(DrawCmd));
                gl.DrawArraysInstanced(kGL_TRIANGLES, 0, 6, static_cast<int>(end - idx));
                idx = end;
            } else {
                std::size_t end = idx + 1;
                unsigned int bound_tex = fallback_tex;
                if (head.kind == 4u) {
                    std::int32_t tslot = static_cast<std::int32_t>((head.flags >> CMD_SLOT_SHIFT) & 0xFFFFu);
                    bound_tex = lookup_tex(*this, tslot);
                    while (end < cmds.size() && !is_rich(cmds[end]) && cmds[end].kind != 7u) {
                        if (cmds[end].kind == 4u &&
                            static_cast<std::int32_t>((cmds[end].flags >> CMD_SLOT_SHIFT) & 0xFFFFu) != tslot) {
                            break;
                        }
                        ++end;
                    }
                } else {
                    while (end < cmds.size() && !is_rich(cmds[end]) && cmds[end].kind != 7u && cmds[end].kind != 4u) {
                        ++end;
                    }
                }
                gl.UseProgram(fast_prog);
                gl.Uniform2f(fast_u_vp, std::max(vp_w, 1.0f), std::max(vp_h, 1.0f));
                gl.Uniform1f(fast_u_dpi, safe_dpi);
                gl.Uniform1i(fast_u_atlas, 0);
                gl.Uniform1i(fast_u_tex, 1);
                gl.ActiveTexture(kGL_TEXTURE0);
                gl.BindTexture(kGL_TEXTURE_2D, atlas_tex ? atlas_tex : fallback_tex);
                gl.ActiveTexture(kGL_TEXTURE1);
                gl.BindTexture(kGL_TEXTURE_2D, bound_tex ? bound_tex : fallback_tex);
                bind_instance_offset(idx * sizeof(DrawCmd));
                gl.DrawArraysInstanced(kGL_TRIANGLES, 0, 6, static_cast<int>(end - idx));
                idx = end;
            }
        }
    }

    void destroy() {
        if (fast_prog && gl.DeleteProgram) { gl.DeleteProgram(fast_prog); fast_prog = 0; }
        if (rich_prog && gl.DeleteProgram) { gl.DeleteProgram(rich_prog); rich_prog = 0; }
        for (auto& [k, cp] : custom_progs) {
            (void)k;
            if (cp.prog && gl.DeleteProgram) gl.DeleteProgram(cp.prog);
        }
        custom_progs.clear();
        for (auto& [k, tx] : textures) {
            (void)k;
            if (tx.id && gl.DeleteTextures) gl.DeleteTextures(1, &tx.id);
        }
        textures.clear();
        if (atlas_tex && gl.DeleteTextures) { gl.DeleteTextures(1, &atlas_tex); atlas_tex = 0; }
        if (fallback_tex && gl.DeleteTextures) { gl.DeleteTextures(1, &fallback_tex); fallback_tex = 0; }
        if (quad_vbo && gl.DeleteBuffers) { gl.DeleteBuffers(1, &quad_vbo); quad_vbo = 0; }
        if (inst_vbo && gl.DeleteBuffers) { gl.DeleteBuffers(1, &inst_vbo); inst_vbo = 0; }
        if (vao && gl.DeleteVertexArrays) { gl.DeleteVertexArrays(1, &vao); vao = 0; }
    }
};

} // namespace cfire::gfx::gl
