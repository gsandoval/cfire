#include <metal_stdlib>
using namespace metal;

struct CfireDrawCmd {
    uint   kind;
    uint   flags;
    float  extra0;
    float  extra1;
    float4 bounds; // x, y, w, h in logical points
    float4 geom;   // primitive geometry payload
    float4 clip;   // min_x, min_y, max_x, max_y
    float4 fill;   // primary straight-alpha RGBA
    float4 border; // border/secondary RGBA (or QuadBezier params)
};

struct CfireFrameUniforms {
    float2 viewport_pt;
    float  dpi_scale;
    float  time_sec;
};

struct CfireVSOut {
    float4 position [[position]];
    float2 world_pt;
    float2 local_pt;
    float2 size_pt;
    float2 uv;
    uint   cmd_idx [[flat]];
};

// Constants matching runtime/core/gfx/draw_cmd.hpp
constant uint CMD_KIND_RECT        = 0u;
constant uint CMD_KIND_CIRCLE      = 1u;
constant uint CMD_KIND_LINE        = 2u;
constant uint CMD_KIND_GLYPH       = 3u;
constant uint CMD_KIND_TEXTURE     = 4u;
constant uint CMD_KIND_QUAD_BEZIER = 5u;
constant uint CMD_KIND_TRI         = 6u;

constant uint CMD_FLAG_DASHED      = 1u << 0;
constant uint CMD_FLAG_GLOW        = 1u << 1;
constant uint CMD_FLAG_CASING      = 1u << 2;
constant uint CMD_CADENCE_SHIFT    = 8u;
constant uint CMD_CADENCE_MASK     = 0xFu << CMD_CADENCE_SHIFT;

inline float4 over_straight(float4 dst, float4 src) {
    if (src.a <= 0.0005) return dst;
    float out_a = src.a + dst.a * (1.0 - src.a);
    if (out_a <= 1e-5) return float4(0.0);
    float inv_a = 1.0 / out_a;
    float da = dst.a * (1.0 - src.a);
    return float4((src.rgb * src.a + dst.rgb * da) * inv_a, out_a);
}

inline float sd_rounded_box(float2 p, float2 b, float r) {
    float rad = clamp(r, 0.0, min(b.x, b.y));
    float2 q = abs(p) - b + rad;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - rad;
}

inline float sd_segment_h(float2 p, float2 a, float2 b, thread float& out_h) {
    float2 pa = p - a;
    float2 ba = b - a;
    float len2 = max(dot(ba, ba), 1e-5);
    out_h = clamp(dot(pa, ba) / len2, 0.0, 1.0);
    return length(pa - ba * out_h);
}

inline float sd_segment(float2 p, float2 a, float2 b) {
    float dummy = 0.0;
    return sd_segment_h(p, a, b, dummy);
}

inline float sd_triangle(float2 p, float2 p0, float2 p1, float2 p2) {
    float2 e0 = p1 - p0;
    float2 e1 = p2 - p1;
    float2 e2 = p0 - p2;
    float2 v0 = p - p0;
    float2 v1 = p - p1;
    float2 v2 = p - p2;

    float2 pq0 = v0 - e0 * clamp(dot(v0, e0) / max(dot(e0, e0), 1e-6), 0.0, 1.0);
    float2 pq1 = v1 - e1 * clamp(dot(v1, e1) / max(dot(e1, e1), 1e-6), 0.0, 1.0);
    float2 pq2 = v2 - e2 * clamp(dot(v2, e2) / max(dot(e2, e2), 1e-6), 0.0, 1.0);

    float s = ((e0.x * e2.y - e0.y * e2.x) >= 0.0) ? 1.0 : -1.0;
    float dx = min(min(dot(pq0, pq0), dot(pq1, pq1)), dot(pq2, pq2));
    float dy = min(min(s * (v0.x * e0.y - v0.y * e0.x),
                       s * (v1.x * e1.y - v1.y * e1.x)),
                       s * (v2.x * e2.y - v2.y * e2.x));
    return -sqrt(dx) * ((dy >= 0.0) ? 1.0 : -1.0);
}

// Shared Vertex Shader: CPU already culled non-intersecting cmds; clamping quad vertices
// to cmd.clip guarantees zero out-of-clip fragments and zero discard_fragment() calls.
vertex CfireVSOut cfire_ui_vertex(
    uint                         vid  [[vertex_id]],
    uint                         iid  [[instance_id]],
    const device CfireDrawCmd*   cmds [[buffer(0)]],
    constant CfireFrameUniforms& u    [[buffer(1)]]
) {
    const float2 quad[6] = {
        float2(0.0, 0.0), float2(1.0, 0.0), float2(0.0, 1.0),
        float2(1.0, 0.0), float2(1.0, 1.0), float2(0.0, 1.0)
    };
    float2 corner = quad[vid];
    CfireDrawCmd cmd = cmds[iid];

    float2 raw_pt = cmd.bounds.xy + corner * cmd.bounds.zw;
    float2 clipped_pt = clamp(raw_pt, cmd.clip.xy, cmd.clip.zw);
    float2 adj_corner = (clipped_pt - cmd.bounds.xy) / max(cmd.bounds.zw, float2(1e-5));

    float2 ndc = (clipped_pt / max(u.viewport_pt, float2(1.0))) * 2.0 - 1.0;
    ndc.y = -ndc.y;

    CfireVSOut out;
    out.position = float4(ndc, 0.0, 1.0);
    out.world_pt = clipped_pt;
    out.local_pt = adj_corner * cmd.bounds.zw;
    out.size_pt  = max(cmd.bounds.zw, float2(1e-4));
    out.uv       = mix(cmd.geom.xy, cmd.geom.zw, adj_corner);
    out.cmd_idx  = iid;
    return out;
}

// Fast-Path Fragment PSO: Rect, Circle, Glyph, Texture
fragment float4 cfire_ui_fast_fragment(
    CfireVSOut                   in       [[stage_in]],
    const device CfireDrawCmd*   cmds     [[buffer(0)]],
    constant CfireFrameUniforms& u        [[buffer(1)]],
    texture2d<float>             atlasTex [[texture(0)]],
    texture2d<float>             boundTex [[texture(1)]]
) {
    CfireDrawCmd cmd = cmds[in.cmd_idx];
    constexpr sampler linSamp(address::clamp_to_edge, filter::linear);
    float aa = 0.75 / max(u.dpi_scale, 1.0);
    float2 world_pt = in.position.xy / max(u.dpi_scale, 1.0);
    float2 local_pt = world_pt - cmd.bounds.xy;

    if (cmd.kind == CMD_KIND_GLYPH) {
        float alpha = atlasTex.sample(linSamp, in.uv).r;
        return float4(cmd.fill.rgb, cmd.fill.a * alpha);
    }

    if (cmd.kind == CMD_KIND_TEXTURE) {
        float4 tex_c = boundTex.sample(linSamp, in.uv);
        float mask_a = 1.0;
        if (cmd.extra0 > 0.0) {
            float2 half_b = in.size_pt * 0.5;
            float d = sd_rounded_box(local_pt - half_b, half_b, cmd.extra0);
            mask_a = 1.0 - smoothstep(-aa, aa, d);
        }
        return float4(tex_c.rgb * cmd.fill.rgb, tex_c.a * cmd.fill.a * mask_a);
    }

    if (cmd.kind == CMD_KIND_CIRCLE) {
        float2 p = world_pt - cmd.geom.xy;
        float rad = cmd.geom.z;
        float bw  = cmd.geom.w;
        float d = length(p) - rad;
        float fill_a = 1.0 - smoothstep(-aa, aa, d);
        float4 out_col = float4(cmd.fill.rgb, cmd.fill.a * fill_a);
        if (bw > 0.0 && cmd.border.a > 0.001) {
            float b_a = (1.0 - smoothstep(-aa, aa, d)) * smoothstep(-bw - aa, -bw + aa, d);
            if ((cmd.flags & CMD_FLAG_DASHED) != 0u) {
                float count = cmd.extra0 > 0.5 ? cmd.extra0 : 8.0;
                float ang = atan2(p.y, p.x) + cmd.extra1;
                float two_pi = 6.28318530718;
                float cyc = fmod((ang + two_pi * 2.0) * count / two_pi, 1.0);
                if (cyc > 0.60) b_a *= 0.2;
            }
            float4 b_col = float4(cmd.border.rgb, cmd.border.a * b_a);
            out_col = over_straight(out_col, b_col);
        }
        return out_col;
    }

    // CMD_KIND_RECT
    float2 half_b = in.size_pt * 0.5;
    float2 p = local_pt - half_b;
    float r = (p.y < 0.0) ? ((p.x < 0.0) ? cmd.geom.x : cmd.geom.y)
                          : ((p.x < 0.0) ? cmd.geom.w : cmd.geom.z);

    if ((cmd.flags & CMD_FLAG_GLOW) != 0u) {
        float spread = max(cmd.extra1, 1.0);
        float2 inner_hb = max(float2(0.5), half_b - spread);
        float d = sd_rounded_box(p, inner_hb, r);
        float glow = (d <= 0.0) ? 1.0 : exp(-d * (2.6 / spread));
        float fade = 1.0 - smoothstep(spread * 0.7, spread, d);
        return float4(cmd.fill.rgb, cmd.fill.a * glow * fade);
    }

    float d = sd_rounded_box(p, half_b, r);
    float fill_a = 1.0 - smoothstep(-aa, aa, d);
    float4 out_col = float4(cmd.fill.rgb, cmd.fill.a * fill_a);
    if (cmd.extra0 > 0.0 && cmd.border.a > 0.001) {
        float b_a = (1.0 - smoothstep(-aa, aa, d)) * smoothstep(-cmd.extra0 - aa, -cmd.extra0 + aa, d);
        if ((cmd.flags & CMD_FLAG_DASHED) != 0u) {
            float dash_cyc = cmd.extra1 > 0.5 ? cmd.extra1 : 8.0;
            float perim = fmod(abs(p.x) + abs(p.y), dash_cyc);
            if (perim > dash_cyc * 0.575) b_a = 0.0;
        }
        float4 b_col = float4(cmd.border.rgb, cmd.border.a * b_a);
        out_col = over_straight(out_col, b_col);
    }
    return out_col;
}

// Rich-Path Fragment PSO: Line (solid/cadences/bloom/casing), QuadBezier, Tri
fragment float4 cfire_ui_rich_fragment(
    CfireVSOut                   in   [[stage_in]],
    const device CfireDrawCmd*   cmds [[buffer(0)]],
    constant CfireFrameUniforms& u    [[buffer(1)]]
) {
    CfireDrawCmd cmd = cmds[in.cmd_idx];
    float aa = 0.75 / max(u.dpi_scale, 1.0);
    float2 world_pt = in.position.xy / max(u.dpi_scale, 1.0);

    if (cmd.kind == CMD_KIND_TRI) {
        float d = sd_triangle(world_pt, cmd.geom.xy, cmd.geom.zw, float2(cmd.extra0, cmd.extra1));
        float a = 1.0 - smoothstep(-aa, aa, d);
        return float4(cmd.fill.rgb, cmd.fill.a * a);
    }

    if (cmd.kind == CMD_KIND_QUAD_BEZIER) {
        float2 p0 = cmd.geom.xy;
        float2 pc = cmd.geom.zw;
        float2 p1 = float2(cmd.extra0, cmd.extra1);
        float min_d = 1e6;
        float best_t = 0.0;
        const int STEPS = 20;
        float2 prev = p0;
        for (int i = 1; i <= STEPS; ++i) {
            float t = float(i) / float(STEPS);
            float omt = 1.0 - t;
            float2 cur = omt * omt * p0 + 2.0 * omt * t * pc + t * t * p1;
            float sd = sd_segment(world_pt, prev, cur);
            if (sd < min_d) {
                min_d = sd;
                best_t = t;
            }
            prev = cur;
        }
        float half_w = max(cmd.border.x, 1.4) * 0.5;
        float arc_a = 1.0 - smoothstep(-aa, aa, min_d - half_w);
        if ((cmd.flags & CMD_FLAG_DASHED) != 0u) {
            float cyc = fmod(best_t * 14.0, 1.0);
            if (cyc > 0.58) arc_a = 0.0;
        }
        return float4(cmd.fill.rgb, cmd.fill.a * arc_a);
    }

    // CMD_KIND_LINE
    float h = 0.0;
    float dist = sd_segment_h(world_pt, cmd.geom.xy, cmd.geom.zw, h);
    float seg_len = length(cmd.geom.zw - cmd.geom.xy);
    float along = h * seg_len;
    float half_w = max(cmd.extra0, 0.8) * 0.5;
    uint cad = (cmd.flags & CMD_CADENCE_MASK) >> CMD_CADENCE_SHIFT;
    if ((cmd.flags & CMD_FLAG_DASHED) != 0u && cad == 0u) cad = 1u;

    float dash_mask = 1.0;
    if (cad == 1u) {
        float dash_cyc = (cmd.extra1 > 0.5 && ((cmd.flags & CMD_FLAG_GLOW) == 0u)) ? cmd.extra1 : 8.0;
        if (fmod(along, dash_cyc) > dash_cyc * 0.56) dash_mask = 0.0;
    } else if (cad == 2u) {
        if (fmod(along, 16.0) > 10.5) dash_mask = 0.25;
    } else if (cad == 3u) {
        if (fmod(along, 9.0) > 5.0) dash_mask = 0.25;
    } else if (cad == 4u) {
        float rail = abs(dist - (half_w + 2.0));
        float rail_a = 1.0 - smoothstep(0.5, 1.3, rail);
        dash_mask = max(0.35, rail_a);
    } else if (cad == 5u) {
        float cyc = fmod(along, 16.0);
        if ((cyc > 7.5 && cyc < 10.0) || cyc > 13.0) dash_mask = 0.25;
    }

    float core_a = (1.0 - smoothstep(half_w - aa, half_w + aa, dist)) * dash_mask;
    if ((cmd.flags & CMD_FLAG_GLOW) != 0u) {
        float bloom_r = max(cmd.extra1, 4.0);
        float inner_hot = (1.0 - smoothstep(half_w * 0.35 - aa, half_w * 0.35 + aa, dist)) * dash_mask;
        float halo_a = exp(-max(dist - half_w, 0.0) * (2.6 / bloom_r)) * 0.42 * dash_mask;
        float out_a = max(core_a, halo_a);
        float3 glow_rgb = mix(cmd.fill.rgb, float3(1.0), inner_hot * 0.45);
        if ((cmd.flags & CMD_FLAG_CASING) != 0u) {
            float case_hw = half_w + 2.2;
            float casing_a = (1.0 - smoothstep(case_hw - aa, case_hw + aa, dist)) * (1.0 - core_a);
            if (casing_a > out_a * 0.6) {
                float3 prussian = float3(0.0431, 0.0863, 0.1686);
                glow_rgb = mix(prussian, glow_rgb, clamp(out_a / max(casing_a, 0.001), 0.0, 1.0));
                out_a = max(out_a, casing_a * 0.92);
            }
        }
        return float4(glow_rgb, cmd.fill.a * out_a);
    }
    return float4(cmd.fill.rgb, cmd.fill.a * core_a);
}
