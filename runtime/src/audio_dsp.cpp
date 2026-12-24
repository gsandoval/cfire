// runtime/src/audio_dsp.cpp — Studio DSP Kernels, Acoustic Synth Voices & PolySynth (libcfire_audio.a)

#include "../abi/cfire_audio_abi.h"
#include "../detail/cfire_portable_math.hpp"
#pragma STDC FP_CONTRACT OFF

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

inline auto safe_f(float v, float fallback) noexcept -> float {
    return std::isfinite(v) ? v : fallback;
}

inline auto flush_denorm(float v) noexcept -> float {
    return (std::abs(v) < 1e-20f || !std::isfinite(v)) ? 0.0f : v;
}

inline auto db_to_lin(float db) noexcept -> float {
    return cfire::pmath::pow(10.0f, std::clamp(safe_f(db, 0.0f), -120.0f, 36.0f) / 20.0f);
}

inline auto soft_clip_tanh(float x, float k) noexcept -> float {
    float norm = cfire::pmath::tanh(k);
    if (norm < 1e-5f) return x;
    return cfire::pmath::tanh(x * k) / norm;
}

inline auto soft_limit_sample(float x, float ceiling) noexcept -> float {
    float c = std::clamp(safe_f(ceiling, 0.95f), 0.05f, 1.0f);
    if (!std::isfinite(x)) return 0.0f;
    float knee = c * 0.85f;
    float ax = std::abs(x);
    if (ax <= knee) return x;
    float sign = x >= 0.0f ? 1.0f : -1.0f;
    float excess = ax - knee;
    float span = std::max(1e-4f, c - knee);
    float shaped = knee + span * cfire::pmath::tanh(excess / span);
    return sign * std::min(shaped, c);
}

inline auto pack_f32_bytes(const std::vector<float>& pcm) -> cfire_owned_bytes {
    std::size_t byte_len = pcm.size() * sizeof(float);
    if (byte_len == 0) return cfire_owned_bytes{nullptr, 0, 0};
    return cfire_owned_bytes_copy(reinterpret_cast<const std::uint8_t*>(pcm.data()), byte_len);
}

inline void write_out_wave(
    const std::vector<float>& pcm,
    std::int32_t sr,
    std::int32_t ch,
    cfire_owned_bytes* out_pcm,
    int32_t* out_sr,
    int32_t* out_ch
) {
    if (out_sr) *out_sr = sr;
    if (out_ch) *out_ch = ch;
    if (out_pcm) *out_pcm = pack_f32_bytes(pcm);
}

inline auto next_white(std::uint32_t& rng) noexcept -> float {
    rng = rng * 1664525u + 1013904223u;
    return static_cast<float>(rng & 0x00FFFFFFu) / static_cast<float>(0x00800000u) - 1.0f;
}

inline auto polyblep(float t, float dt) noexcept -> float {
    if (dt <= 0.0f || dt >= 0.5f) return 0.0f;
    if (t < dt) {
        float x = t / dt;
        return x + x - x * x - 1.0f;
    }
    if (t > 1.0f - dt) {
        float x = (t - 1.0f) / dt;
        return x * x + x + x + 1.0f;
    }
    return 0.0f;
}

struct NoiseGen {
    std::uint32_t rng = 0x51A7F00Du;
    float b0 = 0.0f, b1 = 0.0f, b2 = 0.0f, b3 = 0.0f, b4 = 0.0f, b5 = 0.0f, b6 = 0.0f;
    float brown = 0.0f;
    float tri_int = 0.0f;

    auto white() noexcept -> float {
        return next_white(rng);
    }

    auto pink() noexcept -> float {
        float w = white();
        b0 = flush_denorm(0.99886f * b0 + w * 0.0555179f);
        b1 = flush_denorm(0.99332f * b1 + w * 0.0750759f);
        b2 = flush_denorm(0.96900f * b2 + w * 0.1538520f);
        b3 = flush_denorm(0.86650f * b3 + w * 0.3104856f);
        b4 = flush_denorm(0.55000f * b4 + w * 0.5329522f);
        b5 = flush_denorm(-0.7616f * b5 - w * 0.0168980f);
        float out = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362f;
        b6 = w * 0.115926f;
        return std::clamp(out * 0.18f, -1.0f, 1.0f);
    }

    auto sample_osc(std::int32_t kind, float phase, float dt) noexcept -> float {
        float p = phase - cfire::pmath::floor(phase);
        float cdt = std::clamp(dt, 0.0f, 0.49f);
        switch (kind) {
            case 0: return cfire::pmath::sin(p * kTwoPi);
            case 1: {
                float v = p < 0.5f ? 1.0f : -1.0f;
                v += polyblep(p, cdt);
                float p2 = p + 0.5f;
                if (p2 >= 1.0f) p2 -= 1.0f;
                v -= polyblep(p2, cdt);
                return std::clamp(v, -1.2f, 1.2f);
            }
            case 2: {
                float v = 2.0f * p - 1.0f;
                v -= polyblep(p, cdt);
                return std::clamp(v, -1.2f, 1.2f);
            }
            case 3: {
                if (cdt > 1e-5f) {
                    float sq = p < 0.5f ? 1.0f : -1.0f;
                    sq += polyblep(p, cdt);
                    float p2 = p + 0.5f;
                    if (p2 >= 1.0f) p2 -= 1.0f;
                    sq -= polyblep(p2, cdt);
                    tri_int = flush_denorm(cdt * sq + (1.0f - cdt * 0.5f) * tri_int);
                    return std::clamp(tri_int * 4.0f, -1.0f, 1.0f);
                }
                return 1.0f - 4.0f * std::abs(p - 0.5f);
            }
            case 4: return white();
            case 5: return pink();
            case 6: {
                float w = white();
                brown = flush_denorm((brown + 0.04f * w) * 0.992f);
                return std::clamp(brown * 3.0f, -1.0f, 1.0f);
            }
            default: return cfire::pmath::sin(p * kTwoPi);
        }
    }
};

// Audio EQ Cookbook biquad (Direct Form II Transposed)
struct Biquad {
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f;
    float a1 = 0.0f, a2 = 0.0f;
    float z1 = 0.0f, z2 = 0.0f;

    void reset() noexcept {
        z1 = 0.0f;
        z2 = 0.0f;
    }

    void configure(std::int32_t kind, float sr, float freq_hz, float q, float gain_db = 0.0f) noexcept {
        float fs = std::max(8000.0f, sr);
        float fc = std::clamp(safe_f(freq_hz, 1000.0f), 15.0f, fs * 0.45f);
        float Q = std::clamp(safe_f(q, 0.707f), 0.1f, 24.0f);
        float w0 = kTwoPi * fc / fs;
        float cosw = cfire::pmath::cos(w0);
        float sinw = cfire::pmath::sin(w0);
        float alpha = sinw / (2.0f * Q);
        float A = cfire::pmath::pow(10.0f, std::clamp(safe_f(gain_db, 0.0f), -24.0f, 24.0f) / 40.0f);

        float nb0 = 1.0f, nb1 = 0.0f, nb2 = 0.0f;
        float na0 = 1.0f, na1 = 0.0f, na2 = 0.0f;

        switch (kind) {
            case 0: // Lowpass
                nb0 = (1.0f - cosw) * 0.5f;
                nb1 = 1.0f - cosw;
                nb2 = nb0;
                na0 = 1.0f + alpha;
                na1 = -2.0f * cosw;
                na2 = 1.0f - alpha;
                break;
            case 1: // Highpass
                nb0 = (1.0f + cosw) * 0.5f;
                nb1 = -(1.0f + cosw);
                nb2 = nb0;
                na0 = 1.0f + alpha;
                na1 = -2.0f * cosw;
                na2 = 1.0f - alpha;
                break;
            case 2: // Bandpass (constant 0 dB peak gain)
                nb0 = alpha;
                nb1 = 0.0f;
                nb2 = -alpha;
                na0 = 1.0f + alpha;
                na1 = -2.0f * cosw;
                na2 = 1.0f - alpha;
                break;
            case 3: // Notch
                nb0 = 1.0f;
                nb1 = -2.0f * cosw;
                nb2 = 1.0f;
                na0 = 1.0f + alpha;
                na1 = -2.0f * cosw;
                na2 = 1.0f - alpha;
                break;
            case 4: // PeakEq
                nb0 = 1.0f + alpha * A;
                nb1 = -2.0f * cosw;
                nb2 = 1.0f - alpha * A;
                na0 = 1.0f + alpha / A;
                na1 = -2.0f * cosw;
                na2 = 1.0f - alpha / A;
                break;
            case 5: { // LowShelf
                float sqA = std::sqrt(A);
                float tsa = 2.0f * sqA * alpha;
                nb0 = A * ((A + 1.0f) - (A - 1.0f) * cosw + tsa);
                nb1 = 2.0f * A * ((A - 1.0f) - (A + 1.0f) * cosw);
                nb2 = A * ((A + 1.0f) - (A - 1.0f) * cosw - tsa);
                na0 = (A + 1.0f) + (A - 1.0f) * cosw + tsa;
                na1 = -2.0f * ((A - 1.0f) + (A + 1.0f) * cosw);
                na2 = (A + 1.0f) + (A - 1.0f) * cosw - tsa;
                break;
            }
            case 6: { // HighShelf
                float sqA = std::sqrt(A);
                float tsa = 2.0f * sqA * alpha;
                nb0 = A * ((A + 1.0f) + (A - 1.0f) * cosw + tsa);
                nb1 = -2.0f * A * ((A - 1.0f) + (A + 1.0f) * cosw);
                nb2 = A * ((A + 1.0f) + (A - 1.0f) * cosw - tsa);
                na0 = (A + 1.0f) - (A - 1.0f) * cosw + tsa;
                na1 = 2.0f * ((A - 1.0f) - (A + 1.0f) * cosw);
                na2 = (A + 1.0f) - (A - 1.0f) * cosw - tsa;
                break;
            }
            default:
                break;
        }
        float inv_a0 = 1.0f / std::max(1e-7f, std::abs(na0));
        if (na0 < 0.0f) inv_a0 = -inv_a0;
        b0 = nb0 * inv_a0;
        b1 = nb1 * inv_a0;
        b2 = nb2 * inv_a0;
        a1 = na1 * inv_a0;
        a2 = na2 * inv_a0;
    }

    auto process(float x) noexcept -> float {
        float y = b0 * x + z1;
        z1 = flush_denorm(b1 * x - a1 * y + z2);
        z2 = flush_denorm(b2 * x - a2 * y);
        return flush_denorm(y);
    }
};

// Cytomic-style state-variable lowpass filter (stable under fast envelope modulation)
struct SvFilter {
    float ic1eq = 0.0f;
    float ic2eq = 0.0f;

    void reset() noexcept {
        ic1eq = 0.0f;
        ic2eq = 0.0f;
    }

    auto process_lp(float v0, float sr, float cutoff_hz, float q) noexcept -> float {
        float fc = std::clamp(safe_f(cutoff_hz, 1200.0f), 20.0f, sr * 0.43f);
        float Q = std::clamp(safe_f(q, 0.707f), 0.3f, 16.0f);
        float g = cfire::pmath::tan(kPi * fc / sr);
        float k = 1.0f / Q;
        float a1 = 1.0f / (1.0f + g * (g + k));
        float a2 = g * a1;
        float a3 = g * a2;
        float v3 = v0 - ic2eq;
        float v1 = a1 * ic1eq + a2 * v3;
        float v2 = ic2eq + a2 * ic1eq + a3 * v3;
        ic1eq = flush_denorm(2.0f * v1 - ic1eq);
        ic2eq = flush_denorm(2.0f * v2 - ic2eq);
        return flush_denorm(v2);
    }
};

// Short Schroeder allpass diffuser for smooth reverb input density
struct Allpass {
    std::vector<float> buf{};
    std::size_t idx = 0;
    float g = 0.55f;

    void configure(std::size_t len, float coeff = 0.55f) {
        std::size_t want = std::max<std::size_t>(4, len);
        if (buf.size() != want) {
            buf.assign(want, 0.0f);
            idx = 0;
        }
        g = std::clamp(coeff, -0.8f, 0.8f);
    }

    auto process(float x) noexcept -> float {
        if (buf.empty()) return x;
        float d_out = buf[idx];
        float v = x + g * d_out;
        buf[idx] = flush_denorm(v);
        idx = (idx + 1) % buf.size();
        return flush_denorm(d_out - g * v);
    }
};

// 4x4 Hadamard Feedback Delay Network stereo reverb with Schroeder diffusion, predelay, and HF damping
struct FdnReverb {
    static constexpr int kLines = 4;
    static constexpr int kDiffusers = 4;
    std::array<Allpass, kDiffusers> diff{};
    std::array<std::vector<float>, kLines> bufs{};
    std::array<std::size_t, kLines> idx{};
    std::array<float, kLines> lp{};
    std::vector<float> predelay{};
    std::size_t pd_idx = 0;
    std::size_t pd_len = 1;
    std::int32_t sr = 48000;
    float feedback = 0.72f;
    float damp_coeff = 0.35f;
    float width = 0.85f;
    float wet = 0.2f;

    void configure(std::int32_t sample_rate, float room, float damp, float predelay_ms, float stereo_width, float wet_mix) {
        sr = std::clamp<std::int32_t>(sample_rate, 8000, 96000);
        float r = std::clamp(safe_f(room, 0.4f), 0.0f, 1.0f);
        float d = std::clamp(safe_f(damp, 0.55f), 0.0f, 0.98f);
        float pd = std::clamp(safe_f(predelay_ms, 12.0f), 0.0f, 120.0f);
        width = std::clamp(safe_f(stereo_width, 0.85f), 0.0f, 1.0f);
        wet = std::clamp(safe_f(wet_mix, 0.2f), 0.0f, 1.0f);

        // 4 cascaded mutually-prime Schroeder allpass diffusers (eliminates metallic flutter)
        constexpr std::array<float, kDiffusers> kDiffMs = {4.3f, 6.1f, 8.3f, 10.7f};
        for (int i = 0; i < kDiffusers; ++i) {
            std::size_t dlen = static_cast<std::size_t>(std::max(4.0f, kDiffMs[static_cast<std::size_t>(i)] * 0.001f * static_cast<float>(sr)));
            diff[static_cast<std::size_t>(i)].configure(dlen, 0.55f);
        }

        // Mutually prime delay times (ms) scaled by room size
        constexpr std::array<float, kLines> kBaseMs = {29.7f, 37.1f, 41.3f, 47.9f};
        float room_scale = 0.55f + r * 0.95f;
        for (int i = 0; i < kLines; ++i) {
            std::size_t want = static_cast<std::size_t>(std::max(16.0f, kBaseMs[static_cast<std::size_t>(i)] * room_scale * 0.001f * static_cast<float>(sr)));
            if (bufs[static_cast<std::size_t>(i)].size() != want) {
                bufs[static_cast<std::size_t>(i)].assign(want, 0.0f);
                idx[static_cast<std::size_t>(i)] = 0;
                lp[static_cast<std::size_t>(i)] = 0.0f;
            }
        }
        pd_len = static_cast<std::size_t>(std::max(1.0f, pd * 0.001f * static_cast<float>(sr)));
        if (predelay.size() != pd_len) {
            predelay.assign(pd_len, 0.0f);
            pd_idx = 0;
        }
        feedback = 0.42f + r * 0.46f;
        damp_coeff = 0.12f + d * 0.72f;
    }

    void process_frame(float in_l, float in_r, float& out_l, float& out_r) noexcept {
        if (wet <= 0.0001f) {
            out_l = in_l;
            out_r = in_r;
            return;
        }
        float mono = (in_l + in_r) * 0.5f;
        float pd_out = predelay[pd_idx];
        predelay[pd_idx] = flush_denorm(mono);
        pd_idx = (pd_idx + 1) % pd_len;

        float diffused = pd_out;
        for (int i = 0; i < kDiffusers; ++i) {
            diffused = diff[static_cast<std::size_t>(i)].process(diffused);
        }

        std::array<float, kLines> y{};
        for (int i = 0; i < kLines; ++i) {
            auto ui = static_cast<std::size_t>(i);
            float raw = bufs[ui][idx[ui]];
            lp[ui] = flush_denorm(raw * (1.0f - damp_coeff) + lp[ui] * damp_coeff);
            y[ui] = lp[ui];
        }

        // Normalized 4x4 Hadamard orthogonal mixing matrix (scale = 0.5)
        float h0 = 0.5f * (y[0] + y[1] + y[2] + y[3]);
        float h1 = 0.5f * (y[0] - y[1] + y[2] - y[3]);
        float h2 = 0.5f * (y[0] + y[1] - y[2] - y[3]);
        float h3 = 0.5f * (y[0] - y[1] - y[2] + y[3]);
        std::array<float, kLines> mix = {h0, h1, h2, h3};

        float side_inj = (in_l - in_r) * 0.2f;
        float inj_l = diffused * 0.5f + side_inj;
        float inj_r = diffused * 0.5f - side_inj;
        std::array<float, kLines> inj = {inj_l, inj_r, -inj_l * 0.7f, inj_r * 0.7f};

        for (int i = 0; i < kLines; ++i) {
            auto ui = static_cast<std::size_t>(i);
            bufs[ui][idx[ui]] = flush_denorm(inj[ui] + mix[ui] * feedback);
            idx[ui] = (idx[ui] + 1) % bufs[ui].size();
        }

        float wl = 0.5f * (y[0] + y[2]);
        float wr = 0.5f * (y[1] + y[3]);
        float wm = 0.5f * (wl + wr);
        float ws = 0.5f * (wl - wr) * width;
        wl = wm + ws;
        wr = wm - ws;

        // Equal-power dry/wet law so wet=1.0 is 100% wet (zero dry bleed)
        float dry = cfire::pmath::cos(wet * (kPi * 0.5f));
        float wet_g = cfire::pmath::sin(wet * (kPi * 0.5f));
        out_l = in_l * dry + wl * wet_g;
        out_r = in_r * dry + wr * wet_g;
    }
};

void apply_reverb_inplace(
    std::vector<float>& stereo,
    std::int32_t sr,
    float room,
    float damp,
    float predelay_ms,
    float width,
    float wet
) {
    if (wet <= 0.001f || stereo.empty()) return;
    FdnReverb rev{};
    rev.configure(sr, room, damp, predelay_ms, width, wet);
    std::size_t frames = stereo.size() / 2;
    for (std::size_t f = 0; f < frames; ++f) {
        float ol = 0.0f, or_ = 0.0f;
        rev.process_frame(stereo[f * 2], stereo[f * 2 + 1], ol, or_);
        stereo[f * 2] = ol;
        stereo[f * 2 + 1] = or_;
    }
}

void apply_click_fade_stereo(std::vector<float>& stereo, std::int32_t sr, float in_ms = 2.0f, float out_ms = 6.0f) noexcept {
    std::size_t frames = stereo.size() / 2;
    if (frames < 2) return;
    std::size_t in_f = std::min(frames / 2, static_cast<std::size_t>(std::max(1.0f, in_ms * 0.001f * static_cast<float>(sr))));
    std::size_t out_f = std::min(frames / 2, static_cast<std::size_t>(std::max(1.0f, out_ms * 0.001f * static_cast<float>(sr))));
    for (std::size_t f = 0; f < in_f; ++f) {
        float g = 0.5f - 0.5f * cfire::pmath::cos(kPi * static_cast<float>(f) / static_cast<float>(in_f));
        stereo[f * 2] *= g;
        stereo[f * 2 + 1] *= g;
    }
    for (std::size_t f = 0; f < out_f; ++f) {
        float g = 0.5f - 0.5f * cfire::pmath::cos(kPi * static_cast<float>(f) / static_cast<float>(out_f));
        std::size_t idx = frames - 1 - f;
        stereo[idx * 2] *= g;
        stereo[idx * 2 + 1] *= g;
    }
}

struct FormantDef {
    std::array<float, 4> freq;
    std::array<float, 4> q;
    std::array<float, 4> amp;
};

auto vowel_formants(std::int32_t v) noexcept -> FormantDef {
    switch (std::clamp<std::int32_t>(v, 0, 5)) {
        case 0: return {{730.0f, 1090.0f, 2440.0f, 3400.0f}, {9.0f, 11.0f, 18.0f, 22.0f}, {1.0f, 0.58f, 0.25f, 0.12f}}; // Ah
        case 1: return {{530.0f, 1840.0f, 2480.0f, 3500.0f}, {8.0f, 14.0f, 19.0f, 22.0f}, {1.0f, 0.52f, 0.28f, 0.12f}}; // Eh
        case 2: return {{270.0f, 2290.0f, 3010.0f, 3600.0f}, {7.0f, 16.0f, 20.0f, 24.0f}, {1.0f, 0.42f, 0.24f, 0.10f}}; // Ee
        case 3: return {{570.0f, 840.0f,  2410.0f, 3300.0f}, {8.0f, 10.0f, 18.0f, 22.0f}, {1.0f, 0.48f, 0.20f, 0.10f}}; // Oh
        case 4: return {{300.0f, 870.0f,  2240.0f, 3250.0f}, {7.0f, 11.0f, 18.0f, 22.0f}, {1.0f, 0.35f, 0.16f, 0.08f}}; // Oo
        case 5: return {{640.0f, 1190.0f, 2390.0f, 3350.0f}, {8.0f, 12.0f, 18.0f, 22.0f}, {1.0f, 0.50f, 0.22f, 0.10f}}; // Uh
        default: return {{730.0f, 1090.0f, 2440.0f, 3400.0f}, {9.0f, 11.0f, 18.0f, 22.0f}, {1.0f, 0.58f, 0.25f, 0.12f}};
    }
}

struct KarplusString {
    std::vector<float> buf{};
    std::size_t write_pos = 0;
    float delay_len = 100.0f;
    std::size_t int_delay = 100;
    float ap_coeff = 0.0f;
    float ap_x1 = 0.0f;
    float ap_y1 = 0.0f;
    float lp_state = 0.0f;
    float damping = 0.45f;
    float fb_gain = 0.994f;
    float cached_decay = -1.0f;
    float cached_freq = -1.0f;
    Biquad body_eq{};

    void update_fb(float decay_sec, float freq) noexcept {
        float dec = std::clamp(safe_f(decay_sec, 1.2f), 0.05f, 12.0f);
        float f = std::max(28.0f, freq);
        if (dec != cached_decay || f != cached_freq) {
            cached_decay = dec;
            cached_freq = f;
            float rt60_cycles = std::max(4.0f, dec * f);
            fb_gain = std::clamp(cfire::pmath::pow(0.001f, 1.0f / rt60_cycles), 0.85f, 0.9992f);
        }
    }

    void trigger(float sr, float hz, float velocity, float pick_pos, float damp, float bright, float body_res, float body_hz, std::uint32_t seed) {
        float freq = std::clamp(safe_f(hz, 220.0f), 28.0f, sr * 0.22f);
        damping = std::clamp(safe_f(damp, 0.45f), 0.02f, 0.92f);
        // Compensate fractional delay for one-pole LP group delay
        float lp_delay = damping * 0.6f;
        delay_len = std::max(4.0f, sr / freq - lp_delay);
        float id_f = std::max(2.0f, cfire::pmath::floor(delay_len - 0.5f));
        int_delay = static_cast<std::size_t>(id_f);
        float delta = std::clamp(delay_len - id_f, 0.5f, 1.5f);
        // 1st-order Thiran allpass coefficient (flat magnitude response, exact DC phase delay)
        ap_coeff = (1.0f - delta) / (1.0f + delta);
        ap_x1 = 0.0f;
        ap_y1 = 0.0f;
        std::size_t cap = int_delay + 8;
        buf.assign(cap, 0.0f);
        write_pos = 0;
        lp_state = 0.0f;

        std::size_t exc_len = std::min(cap - 1, static_cast<std::size_t>(std::max(4.0f, delay_len)));
        float ppos = std::clamp(safe_f(pick_pos, 0.22f), 0.05f, 0.5f);
        std::size_t comb_off = static_cast<std::size_t>(std::max(1.0f, static_cast<float>(exc_len) * ppos));

        std::vector<float> noise(exc_len, 0.0f);
        NoiseGen ng{};
        ng.rng = seed != 0u ? seed : 0xA1B2C3D4u;
        for (std::size_t i = 0; i < exc_len; ++i) {
            noise[i] = ng.white() * 0.7f + ng.pink() * 0.3f;
        }
        Biquad exc_lp{};
        float br = std::clamp(safe_f(bright, 0.6f), 0.05f, 1.0f);
        float vel = std::clamp(safe_f(velocity, 0.85f), 0.05f, 1.0f);
        float exc_hz = 600.0f + br * (4500.0f + vel * 6000.0f);
        exc_lp.configure(0, sr, exc_hz, 0.707f);

        float mean = 0.0f;
        for (std::size_t i = 0; i < exc_len; ++i) {
            float s = noise[i];
            if (i >= comb_off) s -= 0.72f * noise[i - comb_off];
            s = exc_lp.process(s) * vel;
            buf[i] = s;
            mean += s;
        }
        if (exc_len > 0) {
            mean /= static_cast<float>(exc_len);
            for (std::size_t i = 0; i < exc_len; ++i) buf[i] -= mean;
        }
        write_pos = exc_len % cap;

        float body_gain_db = std::clamp(safe_f(body_res, 0.4f), 0.0f, 1.0f) * 8.0f;
        body_eq.configure(4, sr, std::clamp(safe_f(body_hz, 190.0f), 60.0f, 1200.0f), 1.6f, body_gain_db);
        cached_decay = -1.0f;
        cached_freq = -1.0f;
        update_fb(1.2f, freq);
    }

    auto step(float decay_sec, float sr, float freq) noexcept -> float {
        (void)sr;
        if (buf.empty()) return 0.0f;
        update_fb(decay_sec, freq);

        std::size_t cap = buf.size();
        std::size_t read_idx = (write_pos + cap - (int_delay % cap)) % cap;
        float x = buf[read_idx];
        // 1st-order Thiran allpass fractional delay
        float delayed = flush_denorm(ap_coeff * x + ap_x1 - ap_coeff * ap_y1);
        ap_x1 = x;
        ap_y1 = delayed;

        // One-pole lowpass damping inside feedback loop
        float damp_mix = std::clamp(damping * 0.72f, 0.02f, 0.78f);
        lp_state = flush_denorm(delayed * (1.0f - damp_mix) + lp_state * damp_mix);
        float next_val = flush_denorm(lp_state * fb_gain);
        buf[write_pos] = next_val;
        write_pos = (write_pos + 1) % cap;
        return flush_denorm(body_eq.process(delayed));
    }
};

inline auto adsr_eval(float env_t, float attack, float decay, float sustain, float release, bool releasing, float rel_start_level, float rel_t) noexcept -> float {
    float a = std::max(0.001f, attack);
    float d = std::max(0.002f, decay);
    float s = std::clamp(sustain, 0.0f, 1.0f);
    float r = std::max(0.004f, release);
    if (releasing) {
        float u = std::clamp(rel_t / r, 0.0f, 1.0f);
        return rel_start_level * (1.0f - u) * (1.0f - u);
    }
    if (env_t < a) return env_t / a;
    if (env_t < a + d) {
        float u = (env_t - a) / d;
        return 1.0f + (s - 1.0f) * u;
    }
    return s;
}

} // namespace

// Per-voice snapshot of instrument parameters so switching patches never mutates ringing notes
struct VoicePatch {
    std::int32_t mode = 0; // 0=Synth, 1=Key, 2=Voice, 3=Pluck, 4=Drum
    float reverb_send = 0.15f;

    // Patch: Synth
    std::int32_t wave_kind = 2;
    float sub_level = 0.2f;
    std::int32_t unison = 3;
    float detune_cents = 10.0f;
    float fm_ratio = 2.0f;
    float fm_index = 0.0f;
    float cutoff_hz = 1600.0f;
    float filter_env_hz = 2200.0f;
    float resonance = 1.1f;
    float attack_sec = 0.01f;
    float decay_sec = 0.22f;
    float sustain = 0.45f;
    float release_sec = 0.22f;
    float drive = 0.15f;

    // Patch: Key
    std::int32_t key_material = 0;
    float key_brightness = 0.55f;
    float key_inharm = 0.15f;
    float key_hammer = 0.35f;
    float key_tine_fm = 0.0f;
    float key_decay = 1.1f;
    float key_release = 0.18f;
    float key_warmth = 0.45f;
    float key_detune = 4.0f;
    float key_width = 0.4f;

    // Patch: Voice
    std::int32_t voice_vowel = 0;
    float voice_formant_shift = 1.0f;
    float voice_breath = 0.18f;
    float voice_vib_hz = 5.2f;
    float voice_vib_cents = 16.0f;
    std::int32_t voice_unison = 1;
    float voice_attack = 0.08f;
    float voice_release = 0.25f;

    // Patch: Pluck
    float pluck_pick = 0.22f;
    float pluck_damping = 0.45f;
    float pluck_bright = 0.6f;
    float pluck_body_res = 0.4f;
    float pluck_body_hz = 190.0f;
    float pluck_decay = 1.3f;
    float pluck_width = 0.3f;

    // Patch: Drum
    std::int32_t drum_kind = 0;
    float drum_pitch_hz = 52.0f;
    float drum_pitch_drop = 3.2f;
    float drum_sweep_ms = 38.0f;
    float drum_decay_sec = 0.32f;
    float drum_click = 0.25f;
    float drum_tone = 0.50f;
    float drum_snare_wire = 0.0f;
    float drum_wire_hz = 2800.0f;
    float drum_metal = 0.0f;
    float drum_drive = 0.20f;
    float drum_room = 0.08f;
};

// Real-time polyphonic synthesizer state
struct cfire_audio_polysynth_s {
    std::atomic<std::size_t> refs{1};
    std::mutex mtx{};
    std::int32_t sr = 48000;
    std::int32_t max_voices = 16;
    float master_volume = 1.0f;
    bool master_reverb_override = false;
    float master_reverb_wet = 0.0f;
    float pitch_bend_semis = 0.0f;
    bool sustain_pedal = false;
    VoicePatch current_patch{};

    struct Voice {
        bool active = false;
        bool releasing = false;
        bool sustained = false;
        std::int32_t id = 0;
        std::uint64_t age = 0;
        VoicePatch patch{};
        float hz = 440.0f;
        float vel = 0.85f;
        float env_t = 0.0f;
        float rel_t = 0.0f;
        float rel_level = 0.0f;
        float last_env = 0.0f;
        std::array<float, 7> phases{};
        std::array<float, 20> modal_phases{}; // up to 10 partials L/R
        std::array<float, 6> metal_phases{};
        float sub_phase = 0.0f;
        float mod_phase = 0.0f;
        float vib_phase = 0.0f;
        float over_phase = 0.0f;
        SvFilter svf_l{};
        SvFilter svf_r{};
        Biquad key_ham_bp{};
        Biquad key_warm_l{};
        Biquad key_warm_r{};
        Biquad drum_lp{};
        Biquad drum_wire_bp{};
        Biquad drum_metal_hp{};
        Biquad drum_click_hp{};
        std::array<Biquad, 4> formants_l{};
        std::array<Biquad, 4> formants_r{};
        KarplusString ks_l{};
        KarplusString ks_r{};
        NoiseGen ng{};
    };

    std::vector<Voice> voices{};
    std::uint64_t next_age = 1;
    std::uint32_t rng_seed = 0x13579BDFu;
    FdnReverb reverb{};

    cfire_audio_polysynth_s(std::int32_t sample_rate, std::int32_t mv)
        : sr(std::clamp<std::int32_t>(sample_rate, 8000, 96000)),
          max_voices(std::clamp<std::int32_t>(mv, 1, 64)) {
        voices.resize(static_cast<std::size_t>(max_voices));
        reverb.configure(sr, 0.38f, 0.55f, 10.0f, 0.85f, 1.0f);
    }
};

extern "C" {

void cfire_audio_wave_biquad(
    float* samples,
    size_t sample_count,
    int32_t sample_rate,
    int32_t channels,
    int32_t kind,
    float cutoff_hz,
    float end_hz,
    float q,
    float gain_db
) {
    if (!samples || sample_count == 0 || sample_rate <= 0 || channels <= 0) return;
    std::int32_t ch = std::clamp<int32_t>(channels, 1, 2);
    std::size_t frames = sample_count / static_cast<std::size_t>(ch);
    if (frames == 0) return;

    float fs = static_cast<float>(sample_rate);
    float f0 = std::clamp(safe_f(cutoff_hz, 1200.0f), 15.0f, fs * 0.45f);
    float f1 = (std::isfinite(end_hz) && end_hz > 0.0f) ? std::clamp(end_hz, 15.0f, fs * 0.45f) : f0;
    bool sweeping = std::abs(f1 - f0) > 0.5f;

    std::array<Biquad, 2> filters{};
    for (std::int32_t c = 0; c < ch; ++c) {
        filters[static_cast<std::size_t>(c)].configure(kind, fs, f0, q, gain_db);
    }
    float ratio = f1 / f0;
    for (std::size_t f = 0; f < frames; ++f) {
        if (sweeping && (f & 31u) == 0u) {
            float u = static_cast<float>(f) / static_cast<float>(std::max<std::size_t>(1, frames - 1));
            float fc = f0 * cfire::pmath::pow(ratio, u);
            for (std::int32_t c = 0; c < ch; ++c) {
                filters[static_cast<std::size_t>(c)].configure(kind, fs, fc, q, gain_db);
            }
        }
        for (std::int32_t c = 0; c < ch; ++c) {
            std::size_t idx = f * static_cast<std::size_t>(ch) + static_cast<std::size_t>(c);
            samples[idx] = filters[static_cast<std::size_t>(c)].process(safe_f(samples[idx], 0.0f));
        }
    }
}

void cfire_audio_wave_saturate(float* samples, size_t sample_count, float drive) {
    if (!samples || sample_count == 0) return;
    float d = std::clamp(safe_f(drive, 0.35f), 0.0f, 1.0f);
    if (d <= 0.001f) return;
    float k = 1.0f + d * 4.5f;
    for (size_t i = 0; i < sample_count; ++i) {
        samples[i] = soft_clip_tanh(safe_f(samples[i], 0.0f), k);
    }
}

void cfire_audio_wave_normalize(float* samples, size_t sample_count, float target_db, float ceiling) {
    if (!samples || sample_count == 0) return;
    float tdb = safe_f(target_db, -1.5f);
    if (tdb > -120.0f) {
        float peak = 0.0f;
        for (size_t i = 0; i < sample_count; ++i) {
            float av = std::abs(safe_f(samples[i], 0.0f));
            if (av > peak) peak = av;
        }
        if (peak > 1e-6f) {
            float gain = db_to_lin(tdb) / peak;
            for (size_t i = 0; i < sample_count; ++i) {
                samples[i] = safe_f(samples[i], 0.0f) * gain;
            }
        }
    }
    if (std::isfinite(ceiling) && ceiling > 0.0f) {
        for (size_t i = 0; i < sample_count; ++i) {
            samples[i] = soft_limit_sample(samples[i], ceiling);
        }
    }
}

void cfire_audio_wave_gain(float* samples, size_t sample_count, float gain_mul) {
    if (!samples || sample_count == 0) return;
    float g = std::clamp(safe_f(gain_mul, 1.0f), 0.0f, 16.0f);
    for (size_t i = 0; i < sample_count; ++i) {
        samples[i] = safe_f(samples[i], 0.0f) * g;
    }
}

void cfire_audio_wave_fade(
    float* samples,
    size_t sample_count,
    int32_t sample_rate,
    int32_t channels,
    float fade_in_sec,
    float fade_out_sec
) {
    if (!samples || sample_count == 0 || sample_rate <= 0 || channels <= 0) return;
    std::int32_t ch = std::clamp<int32_t>(channels, 1, 2);
    std::size_t frames = sample_count / static_cast<std::size_t>(ch);
    if (frames == 0) return;
    float sr = static_cast<float>(sample_rate);
    std::size_t in_f = static_cast<std::size_t>(std::max(0.0f, safe_f(fade_in_sec, 0.0f) * sr));
    std::size_t out_f = static_cast<std::size_t>(std::max(0.0f, safe_f(fade_out_sec, 0.0f) * sr));
    in_f = std::min(in_f, frames);
    out_f = std::min(out_f, frames);
    for (std::size_t f = 0; f < in_f; ++f) {
        float g = 0.5f - 0.5f * cfire::pmath::cos(kPi * static_cast<float>(f) / static_cast<float>(std::max<std::size_t>(1, in_f)));
        for (std::int32_t c = 0; c < ch; ++c) {
            samples[f * static_cast<std::size_t>(ch) + static_cast<std::size_t>(c)] *= g;
        }
    }
    for (std::size_t f = 0; f < out_f; ++f) {
        float g = 0.5f - 0.5f * cfire::pmath::cos(kPi * static_cast<float>(f) / static_cast<float>(std::max<std::size_t>(1, out_f)));
        std::size_t idx = frames - 1 - f;
        for (std::int32_t c = 0; c < ch; ++c) {
            samples[idx * static_cast<std::size_t>(ch) + static_cast<std::size_t>(c)] *= g;
        }
    }
}

void cfire_audio_wave_pan_widen(
    float* samples,
    size_t sample_count,
    int32_t sample_rate,
    int32_t channels,
    float pan,
    float width
) {
    if (!samples || sample_count == 0 || sample_rate <= 0 || channels <= 0) return;
    std::int32_t ch = std::clamp<int32_t>(channels, 1, 2);
    if (ch < 2) return;
    std::size_t frames = sample_count / 2;
    if (frames == 0) return;

    float w = std::clamp(safe_f(width, 0.0f), 0.0f, 1.0f);
    if (w > 0.001f) {
        std::size_t haas = static_cast<std::size_t>(std::max(1.0f, (0.004f + w * 0.014f) * static_cast<float>(sample_rate)));
        std::vector<float> r_delay(haas, 0.0f);
        std::size_t wp = 0;
        float side_gain = 1.0f + w * 0.85f;
        for (std::size_t f = 0; f < frames; ++f) {
            float l = safe_f(samples[f * 2], 0.0f);
            float r = safe_f(samples[f * 2 + 1], 0.0f);
            float r_del = r_delay[wp];
            r_delay[wp] = r;
            wp = (wp + 1) % haas;
            float r_mix = r * (1.0f - w * 0.35f) + r_del * (w * 0.35f);
            float mid = 0.5f * (l + r_mix);
            float side = 0.5f * (l - r_mix) * side_gain;
            samples[f * 2] = mid + side;
            samples[f * 2 + 1] = mid - side;
        }
    }

    float p = std::clamp(safe_f(pan, 0.0f), -1.0f, 1.0f);
    if (std::abs(p) > 0.001f) {
        float angle = (p + 1.0f) * (kPi * 0.25f);
        // Scale by sqrt(2) so pan=0 preserves unity gain
        float gl = cfire::pmath::cos(angle) * 1.41421356f;
        float gr = cfire::pmath::sin(angle) * 1.41421356f;
        for (std::size_t f = 0; f < frames; ++f) {
            samples[f * 2] *= gl;
            samples[f * 2 + 1] *= gr;
        }
    }
}

void cfire_audio_wave_chorus(
    float* samples,
    size_t sample_count,
    int32_t sample_rate,
    int32_t channels,
    float depth_ms,
    float rate_hz,
    float wet
) {
    if (!samples || sample_count == 0 || sample_rate <= 0 || channels <= 0) return;
    float w = std::clamp(safe_f(wet, 0.3f), 0.0f, 1.0f);
    if (w <= 0.001f) return;
    std::int32_t ch = std::clamp<int32_t>(channels, 1, 2);
    std::size_t frames = sample_count / static_cast<std::size_t>(ch);
    if (frames == 0) return;

    float sr = static_cast<float>(sample_rate);
    float d_ms = std::clamp(safe_f(depth_ms, 3.5f), 0.2f, 18.0f);
    // Keep base delay strictly larger than depth modulation so read offset never goes negative
    float base_ms = std::max(14.0f, d_ms + 2.0f);
    float rate = std::clamp(safe_f(rate_hz, 0.8f), 0.05f, 8.0f);
    std::size_t cap = static_cast<std::size_t>(cfire::pmath::ceil((base_ms + d_ms + 4.0f) * 0.001f * sr));
    std::vector<float> buf_l(cap, 0.0f);
    std::vector<float> buf_r(cap, 0.0f);
    std::size_t wp = 0;
    float phase = 0.0f;
    float inc = rate / sr;
    float dry = cfire::pmath::cos(w * (kPi * 0.5f));
    float wet_g = cfire::pmath::sin(w * (kPi * 0.5f));

    auto read_frac = [&](const std::vector<float>& b, float delay_samps) noexcept -> float {
        float rf = static_cast<float>(wp) - std::max(0.0f, delay_samps);
        while (rf < 0.0f) rf += static_cast<float>(cap);
        std::size_t i0 = static_cast<std::size_t>(rf) % cap;
        std::size_t i1 = (i0 + 1) % cap;
        float frac = rf - cfire::pmath::floor(rf);
        return b[i0] + (b[i1] - b[i0]) * frac;
    };

    for (std::size_t f = 0; f < frames; ++f) {
        float in_l = safe_f(samples[f * static_cast<std::size_t>(ch)], 0.0f);
        float in_r = (ch == 2) ? safe_f(samples[f * 2 + 1], 0.0f) : in_l;
        buf_l[wp] = in_l;
        buf_r[wp] = in_r;

        float dl = (base_ms + d_ms * cfire::pmath::sin(phase * kTwoPi)) * 0.001f * sr;
        float dr = (base_ms + d_ms * cfire::pmath::cos(phase * kTwoPi)) * 0.001f * sr;
        float wl = read_frac(buf_l, dl);
        float wr = read_frac(buf_r, dr);

        samples[f * static_cast<std::size_t>(ch)] = in_l * dry + wl * wet_g;
        if (ch == 2) samples[f * 2 + 1] = in_r * dry + wr * wet_g;

        wp = (wp + 1) % cap;
        phase += inc;
        if (phase >= 1.0f) phase -= 1.0f;
    }
}

void cfire_audio_wave_trim_silence_out(
    const float* samples,
    size_t sample_count,
    int32_t channels,
    float threshold_db,
    cfire_owned_bytes* out_pcm
) {
    if (!out_pcm) return;
    *out_pcm = cfire_owned_bytes{nullptr, 0, 0};
    if (!samples || sample_count == 0 || channels <= 0) return;
    std::int32_t ch = std::clamp<int32_t>(channels, 1, 2);
    std::size_t frames = sample_count / static_cast<std::size_t>(ch);
    if (frames == 0) return;

    float thr = db_to_lin(std::clamp(safe_f(threshold_db, -60.0f), -100.0f, -6.0f));
    std::size_t first = frames;
    std::size_t last = 0;
    for (std::size_t f = 0; f < frames; ++f) {
        float pk = 0.0f;
        for (std::int32_t c = 0; c < ch; ++c) {
            float av = std::abs(safe_f(samples[f * static_cast<std::size_t>(ch) + static_cast<std::size_t>(c)], 0.0f));
            if (av > pk) pk = av;
        }
        if (pk >= thr) {
            if (first == frames) first = f;
            last = f;
        }
    }
    if (first == frames) {
        std::vector<float> tiny(static_cast<std::size_t>(ch), 0.0f);
        *out_pcm = pack_f32_bytes(tiny);
        return;
    }
    std::size_t start_i = first * static_cast<std::size_t>(ch);
    std::size_t end_i = (last + 1) * static_cast<std::size_t>(ch);
    std::vector<float> out(samples + start_i, samples + end_i);
    *out_pcm = pack_f32_bytes(out);
}

void cfire_audio_wave_delay_out(
    const float* samples,
    size_t sample_count,
    int32_t sample_rate,
    int32_t channels,
    float time_sec,
    float feedback,
    float damp_hz,
    bool ping_pong,
    float wet,
    float tail_sec,
    cfire_owned_bytes* out_pcm
) {
    if (!out_pcm) return;
    *out_pcm = cfire_owned_bytes{nullptr, 0, 0};
    if (!samples || sample_count == 0 || sample_rate <= 0 || channels <= 0) return;
    std::int32_t sr = std::clamp<int32_t>(sample_rate, 8000, 96000);
    std::int32_t ch = std::clamp<int32_t>(channels, 1, 2);
    std::size_t in_frames = sample_count / static_cast<std::size_t>(ch);
    std::size_t tail_frames = static_cast<std::size_t>(std::max(0.0f, std::min(10.0f, safe_f(tail_sec, 0.0f)) * static_cast<float>(sr)));
    std::size_t total_frames = in_frames + tail_frames;
    if (total_frames == 0) return;

    float d_sec = std::clamp(safe_f(time_sec, 0.18f), 0.01f, 2.5f);
    std::size_t delay_f = static_cast<std::size_t>(std::max(1.0f, d_sec * static_cast<float>(sr)));
    float fb = std::clamp(safe_f(feedback, 0.35f), 0.0f, 0.94f);
    float w = std::clamp(safe_f(wet, 0.25f), 0.0f, 1.0f);
    float cut = std::clamp(safe_f(damp_hz, 3500.0f), 200.0f, static_cast<float>(sr) * 0.45f);
    float lp_a = std::clamp(1.0f - cfire::pmath::exp(-kTwoPi * cut / static_cast<float>(sr)), 0.02f, 1.0f);

    std::vector<float> buf_l(delay_f, 0.0f);
    std::vector<float> buf_r(delay_f, 0.0f);
    std::vector<float> out(total_frames * static_cast<std::size_t>(ch), 0.0f);
    std::size_t wp = 0;
    float lp_l = 0.0f;
    float lp_r = 0.0f;
    float dry = cfire::pmath::cos(w * (kPi * 0.5f));
    float wet_g = cfire::pmath::sin(w * (kPi * 0.5f));

    for (std::size_t f = 0; f < total_frames; ++f) {
        float in_l = 0.0f, in_r = 0.0f;
        if (f < in_frames) {
            in_l = safe_f(samples[f * static_cast<std::size_t>(ch)], 0.0f);
            in_r = (ch == 2) ? safe_f(samples[f * 2 + 1], 0.0f) : in_l;
        }
        float dl = buf_l[wp];
        float dr = buf_r[wp];
        lp_l = flush_denorm(lp_l + lp_a * (dl - lp_l));
        lp_r = flush_denorm(lp_r + lp_a * (dr - lp_r));
        if (ping_pong && ch == 2) {
            buf_l[wp] = flush_denorm(in_l + lp_r * fb);
            buf_r[wp] = flush_denorm(in_r + lp_l * fb);
        } else {
            buf_l[wp] = flush_denorm(in_l + lp_l * fb);
            buf_r[wp] = flush_denorm(in_r + lp_r * fb);
        }
        out[f * static_cast<std::size_t>(ch)] = in_l * dry + lp_l * wet_g;
        if (ch == 2) out[f * 2 + 1] = in_r * dry + lp_r * wet_g;
        wp = (wp + 1) % delay_f;
    }
    *out_pcm = pack_f32_bytes(out);
}

void cfire_audio_wave_reverb_out(
    const float* samples,
    size_t sample_count,
    int32_t sample_rate,
    int32_t channels,
    float room,
    float damp,
    float predelay_ms,
    float width,
    float wet,
    float tail_sec,
    cfire_owned_bytes* out_pcm
) {
    if (!out_pcm) return;
    *out_pcm = cfire_owned_bytes{nullptr, 0, 0};
    if (!samples || sample_count == 0 || sample_rate <= 0 || channels <= 0) return;
    std::int32_t sr = std::clamp<int32_t>(sample_rate, 8000, 96000);
    std::int32_t ch = std::clamp<int32_t>(channels, 1, 2);
    std::size_t in_frames = sample_count / static_cast<std::size_t>(ch);
    std::size_t tail_frames = static_cast<std::size_t>(std::max(0.0f, std::min(10.0f, safe_f(tail_sec, 0.0f)) * static_cast<float>(sr)));
    std::size_t total_frames = in_frames + tail_frames;
    if (total_frames == 0) return;

    FdnReverb rev{};
    rev.configure(sr, room, damp, predelay_ms, width, wet);
    std::vector<float> out(total_frames * static_cast<std::size_t>(ch), 0.0f);
    for (std::size_t f = 0; f < total_frames; ++f) {
        float in_l = 0.0f, in_r = 0.0f;
        if (f < in_frames) {
            in_l = safe_f(samples[f * static_cast<std::size_t>(ch)], 0.0f);
            in_r = (ch == 2) ? safe_f(samples[f * 2 + 1], 0.0f) : in_l;
        }
        float ol = 0.0f, or_ = 0.0f;
        rev.process_frame(in_l, in_r, ol, or_);
        if (ch == 2) {
            out[f * 2] = ol;
            out[f * 2 + 1] = or_;
        } else {
            out[f] = 0.5f * (ol + or_);
        }
    }
    *out_pcm = pack_f32_bytes(out);
}

float cfire_audio_powf(float base, float exp) {
    return cfire::pmath::pow(base, exp);
}

void cfire_audio_wave_mix_inplace(
    float* dst,
    size_t dst_count,
    int32_t dst_sr,
    int32_t dst_ch,
    const float* src,
    size_t src_count,
    int32_t src_sr,
    int32_t src_ch,
    float offset_sec,
    float gain,
    float pan
) {
    if (!dst || dst_count == 0 || !src || src_count == 0) return;
    std::int32_t d_sr = std::clamp<int32_t>(dst_sr > 0 ? dst_sr : 48000, 8000, 96000);
    std::int32_t d_ch = std::clamp<int32_t>(dst_ch > 0 ? dst_ch : 2, 1, 2);
    std::size_t d_frames = dst_count / static_cast<std::size_t>(d_ch);

    std::int32_t s_sr = std::clamp<int32_t>(src_sr > 0 ? src_sr : d_sr, 8000, 96000);
    std::int32_t s_ch = std::clamp<int32_t>(src_ch > 0 ? src_ch : d_ch, 1, 2);
    std::size_t s_frames = src_count / static_cast<std::size_t>(s_ch);

    double ratio = static_cast<double>(s_sr) / static_cast<double>(d_sr);
    std::size_t resamp_frames = s_frames > 0 ? static_cast<std::size_t>(cfire::pmath::ceil_d(static_cast<double>(s_frames) / ratio)) : 0;
    std::size_t off_frames = static_cast<std::size_t>(std::max(0.0f, safe_f(offset_sec, 0.0f) * static_cast<float>(d_sr)));
    if (off_frames >= d_frames) return;
    std::size_t n_mix = std::min(resamp_frames, d_frames - off_frames);

    float g = std::clamp(safe_f(gain, 1.0f), 0.0f, 16.0f);
    float p = std::clamp(safe_f(pan, 0.0f), -1.0f, 1.0f);
    float angle = (p + 1.0f) * (kPi * 0.25f);
    float gl = cfire::pmath::cos(angle) * 1.41421356f * g;
    float gr = cfire::pmath::sin(angle) * 1.41421356f * g;

    if (s_sr == d_sr && s_ch == d_ch) {
        if (d_ch == 2) {
            for (std::size_t f = 0; f < n_mix; ++f) {
                std::size_t si = f * 2;
                std::size_t di = (off_frames + f) * 2;
                dst[di] += safe_f(src[si], 0.0f) * gl;
                dst[di + 1] += safe_f(src[si + 1], 0.0f) * gr;
            }
        } else {
            for (std::size_t f = 0; f < n_mix; ++f) {
                float sv = safe_f(src[f], 0.0f);
                dst[off_frames + f] += 0.5f * (sv * gl + sv * gr);
            }
        }
        return;
    }

    for (std::size_t f = 0; f < n_mix; ++f) {
        double src_pos = static_cast<double>(f) * ratio;
        std::size_t i0 = static_cast<std::size_t>(src_pos);
        if (i0 >= s_frames) break;
        std::size_t i1 = std::min(i0 + 1, s_frames - 1);
        float frac = static_cast<float>(src_pos - static_cast<double>(i0));
        float sl = 0.0f, sr_v = 0.0f;
        if (s_ch == 1) {
            float v0 = safe_f(src[i0], 0.0f);
            float v1 = safe_f(src[i1], 0.0f);
            sl = v0 + (v1 - v0) * frac;
            sr_v = sl;
        } else {
            float l0 = safe_f(src[i0 * 2], 0.0f);
            float r0 = safe_f(src[i0 * 2 + 1], 0.0f);
            float l1 = safe_f(src[i1 * 2], 0.0f);
            float r1 = safe_f(src[i1 * 2 + 1], 0.0f);
            sl = l0 + (l1 - l0) * frac;
            sr_v = r0 + (r1 - r0) * frac;
        }
        std::size_t di = off_frames + f;
        if (d_ch == 2) {
            dst[di * 2] += sl * gl;
            dst[di * 2 + 1] += sr_v * gr;
        } else {
            dst[di] += 0.5f * (sl * gl + sr_v * gr);
        }
    }
}

void cfire_audio_wave_mix_out(
    const float* dst,
    size_t dst_count,
    int32_t dst_sr,
    int32_t dst_ch,
    const float* src,
    size_t src_count,
    int32_t src_sr,
    int32_t src_ch,
    float offset_sec,
    float gain,
    float pan,
    cfire_owned_bytes* out_pcm
) {
    if (!out_pcm) return;
    *out_pcm = cfire_owned_bytes{nullptr, 0, 0};
    std::int32_t d_sr = std::clamp<int32_t>(dst_sr > 0 ? dst_sr : 48000, 8000, 96000);
    std::int32_t d_ch = std::clamp<int32_t>(dst_ch > 0 ? dst_ch : 2, 1, 2);
    std::size_t d_frames = (dst && dst_count > 0) ? (dst_count / static_cast<std::size_t>(d_ch)) : 0;

    std::int32_t s_sr = std::clamp<int32_t>(src_sr > 0 ? src_sr : d_sr, 8000, 96000);
    std::int32_t s_ch = std::clamp<int32_t>(src_ch > 0 ? src_ch : d_ch, 1, 2);
    std::size_t s_frames = (src && src_count > 0) ? (src_count / static_cast<std::size_t>(s_ch)) : 0;

    double ratio = static_cast<double>(s_sr) / static_cast<double>(d_sr);
    std::size_t resamp_frames = s_frames > 0 ? static_cast<std::size_t>(cfire::pmath::ceil_d(static_cast<double>(s_frames) / ratio)) : 0;
    std::size_t off_frames = static_cast<std::size_t>(std::max(0.0f, safe_f(offset_sec, 0.0f) * static_cast<float>(d_sr)));
    std::size_t total_frames = std::max(d_frames, off_frames + resamp_frames);
    if (total_frames == 0) return;

    std::vector<float> out(total_frames * static_cast<std::size_t>(d_ch), 0.0f);
    if (dst && d_frames > 0) {
        std::memcpy(out.data(), dst, d_frames * static_cast<std::size_t>(d_ch) * sizeof(float));
    }

    float g = std::clamp(safe_f(gain, 1.0f), 0.0f, 16.0f);
    float p = std::clamp(safe_f(pan, 0.0f), -1.0f, 1.0f);
    float angle = (p + 1.0f) * (kPi * 0.25f);
    float gl = cfire::pmath::cos(angle) * 1.41421356f * g;
    float gr = cfire::pmath::sin(angle) * 1.41421356f * g;

    if (src && s_frames > 0) {
        for (std::size_t f = 0; f < resamp_frames; ++f) {
            double src_pos = static_cast<double>(f) * ratio;
            std::size_t i0 = static_cast<std::size_t>(src_pos);
            if (i0 >= s_frames) break;
            std::size_t i1 = std::min(i0 + 1, s_frames - 1);
            float frac = static_cast<float>(src_pos - static_cast<double>(i0));
            float sl = 0.0f, sr_v = 0.0f;
            if (s_ch == 1) {
                float v0 = safe_f(src[i0], 0.0f);
                float v1 = safe_f(src[i1], 0.0f);
                sl = v0 + (v1 - v0) * frac;
                sr_v = sl;
            } else {
                float l0 = safe_f(src[i0 * 2], 0.0f);
                float r0 = safe_f(src[i0 * 2 + 1], 0.0f);
                float l1 = safe_f(src[i1 * 2], 0.0f);
                float r1 = safe_f(src[i1 * 2 + 1], 0.0f);
                sl = l0 + (l1 - l0) * frac;
                sr_v = r0 + (r1 - r0) * frac;
            }
            std::size_t di = off_frames + f;
            if (d_ch == 2) {
                out[di * 2] += sl * gl;
                out[di * 2 + 1] += sr_v * gr;
            } else {
                out[di] += 0.5f * (sl * gl + sr_v * gr);
            }
        }
    }
    *out_pcm = pack_f32_bytes(out);
}

void cfire_audio_wave_mix_colored_noise_burst(
    float* samples,
    size_t sample_count,
    int32_t sample_rate,
    int32_t channels,
    float start_sec,
    float duration_sec,
    float amp,
    float decay_rate,
    int32_t noise_kind,
    uint32_t seed
) {
    if (!samples || sample_count == 0 || sample_rate <= 0 || channels <= 0 || duration_sec <= 0.0f) return;
    std::int32_t ch = std::clamp<int32_t>(channels, 1, 2);
    std::int32_t total = static_cast<std::int32_t>(sample_count / static_cast<std::size_t>(ch));
    if (total <= 0) return;
    float sr = static_cast<float>(sample_rate);
    std::int32_t start_f = std::max<std::int32_t>(0, static_cast<std::int32_t>(safe_f(start_sec, 0.0f) * sr));
    std::int32_t len_f = std::max<std::int32_t>(1, static_cast<std::int32_t>(safe_f(duration_sec, 0.01f) * sr));
    std::int32_t end_f = std::min(total, start_f + len_f);
    if (start_f >= end_f) return;

    NoiseGen ng{};
    ng.rng = seed != 0u ? seed : 0x51A7F00Du;
    int32_t kind = (noise_kind == 4 || noise_kind == 5 || noise_kind == 6) ? noise_kind : 5;
    float dec = std::max(0.0f, safe_f(decay_rate, 12.0f));
    float a = safe_f(amp, 0.5f);
    float atk_sec = std::min(0.0015f, duration_sec * 0.2f);
    for (std::int32_t f = start_f; f < end_f; ++f) {
        float local_t = static_cast<float>(f - start_f) / sr;
        float env = cfire::pmath::exp(-dec * local_t);
        if (atk_sec > 0.0f && local_t < atk_sec) env *= (local_t / atk_sec);
        float val = ng.sample_osc(kind, 0.0f, 0.0f) * a * env;
        for (std::int32_t c = 0; c < ch; ++c) {
            samples[static_cast<std::size_t>(f * ch + c)] += val;
        }
    }
}

void cfire_audio_wave_reverse(float* samples, size_t sample_count, int32_t channels) {
    if (!samples || sample_count == 0 || channels <= 0) return;
    std::int32_t ch = std::clamp<int32_t>(channels, 1, 2);
    std::size_t frames = sample_count / static_cast<std::size_t>(ch);
    if (frames < 2) return;
    std::size_t lo = 0;
    std::size_t hi = frames - 1;
    while (lo < hi) {
        for (std::int32_t c = 0; c < ch; ++c) {
            std::swap(samples[lo * static_cast<std::size_t>(ch) + static_cast<std::size_t>(c)],
                      samples[hi * static_cast<std::size_t>(ch) + static_cast<std::size_t>(c)]);
        }
        ++lo;
        --hi;
    }
}

void cfire_audio_wave_metrics(
    const float* samples,
    size_t sample_count,
    float* out_peak_db,
    float* out_rms_db
) {
    float peak = 0.0f;
    double sum_sq = 0.0;
    if (samples && sample_count > 0) {
        for (size_t i = 0; i < sample_count; ++i) {
            float v = safe_f(samples[i], 0.0f);
            float av = std::abs(v);
            if (av > peak) peak = av;
            sum_sq += static_cast<double>(v) * static_cast<double>(v);
        }
    }
    float rms = (sample_count > 0) ? static_cast<float>(std::sqrt(sum_sq / static_cast<double>(sample_count))) : 0.0f;
    if (out_peak_db) *out_peak_db = (peak > 1e-6f) ? std::max(-120.0f, 20.0f * cfire::pmath::log10(peak)) : -120.0f;
    if (out_rms_db) *out_rms_db = (rms > 1e-6f) ? std::max(-120.0f, 20.0f * cfire::pmath::log10(rms)) : -120.0f;
}

void cfire_audio_wave_slice_out(
    const float* samples,
    size_t sample_count,
    int32_t sample_rate,
    int32_t channels,
    float start_sec,
    float end_sec,
    cfire_owned_bytes* out_pcm
) {
    if (!out_pcm) return;
    *out_pcm = cfire_owned_bytes{nullptr, 0, 0};
    if (!samples || sample_count == 0 || sample_rate <= 0 || channels <= 0) return;
    std::int32_t ch = std::clamp<int32_t>(channels, 1, 2);
    std::size_t frames = sample_count / static_cast<std::size_t>(ch);
    if (frames == 0) return;
    float fs = static_cast<float>(sample_rate);
    std::size_t s0 = static_cast<std::size_t>(std::max(0.0f, safe_f(start_sec, 0.0f) * fs));
    std::size_t s1 = static_cast<std::size_t>(std::max(0.0f, safe_f(end_sec, static_cast<float>(frames) / fs) * fs));
    s0 = std::min(s0, frames);
    s1 = std::min(s1, frames);
    if (s1 <= s0) return;
    std::vector<float> out(samples + s0 * static_cast<std::size_t>(ch), samples + s1 * static_cast<std::size_t>(ch));
    *out_pcm = pack_f32_bytes(out);
}

void cfire_audio_wave_pitch_shift_out(
    const float* samples,
    size_t sample_count,
    int32_t sample_rate,
    int32_t channels,
    float semitones,
    cfire_owned_bytes* out_pcm
) {
    if (!out_pcm) return;
    *out_pcm = cfire_owned_bytes{nullptr, 0, 0};
    if (!samples || sample_count == 0 || sample_rate <= 0 || channels <= 0) return;
    std::int32_t sr = std::clamp<int32_t>(sample_rate, 8000, 96000);
    std::int32_t ch = std::clamp<int32_t>(channels, 1, 2);
    std::size_t in_frames = sample_count / static_cast<std::size_t>(ch);
    if (in_frames == 0) return;

    float semi = std::clamp(safe_f(semitones, 0.0f), -36.0f, 36.0f);
    double rate = cfire::pmath::pow_d(2.0, static_cast<double>(semi) / 12.0);
    std::size_t out_frames = static_cast<std::size_t>(std::max(1.0, std::min(static_cast<double>(sr) * 120.0, cfire::pmath::round_d(static_cast<double>(in_frames) / rate))));
    std::vector<float> out(out_frames * static_cast<std::size_t>(ch), 0.0f);

    auto get_s = [&](std::int64_t f, std::int32_t c) noexcept -> float {
        std::int64_t cf = std::clamp<std::int64_t>(f, 0, static_cast<std::int64_t>(in_frames) - 1);
        return safe_f(samples[static_cast<std::size_t>(cf) * static_cast<std::size_t>(ch) + static_cast<std::size_t>(c)], 0.0f);
    };
    auto hermite = [](float ym1, float y0, float y1, float y2, float t) noexcept -> float {
        float c0 = y0;
        float c1 = 0.5f * (y1 - ym1);
        float c2 = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
        float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
        return ((c3 * t + c2) * t + c1) * t + c0;
    };

    for (std::size_t f = 0; f < out_frames; ++f) {
        double pos = static_cast<double>(f) * rate;
        std::int64_t i0 = static_cast<std::int64_t>(pos);
        float frac = static_cast<float>(pos - static_cast<double>(i0));
        for (std::int32_t c = 0; c < ch; ++c) {
            out[f * static_cast<std::size_t>(ch) + static_cast<std::size_t>(c)] =
                hermite(get_s(i0 - 1, c), get_s(i0, c), get_s(i0 + 1, c), get_s(i0 + 2, c), frac);
        }
    }
    *out_pcm = pack_f32_bytes(out);
}

void cfire_audio_wave_append_out(
    const float* a,
    size_t a_count,
    int32_t a_sr,
    int32_t a_ch,
    const float* b,
    size_t b_count,
    int32_t b_sr,
    int32_t b_ch,
    float crossfade_sec,
    cfire_owned_bytes* out_pcm
) {
    if (!out_pcm) return;
    *out_pcm = cfire_owned_bytes{nullptr, 0, 0};
    std::int32_t s_rate = std::clamp<int32_t>(a_sr > 0 ? a_sr : 48000, 8000, 96000);
    std::int32_t n_ch = std::clamp<int32_t>(a_ch > 0 ? a_ch : 2, 1, 2);
    std::size_t af = (a && a_count > 0) ? (a_count / static_cast<std::size_t>(n_ch)) : 0;

    std::int32_t src_sr = std::clamp<int32_t>(b_sr > 0 ? b_sr : s_rate, 8000, 96000);
    std::int32_t src_ch = std::clamp<int32_t>(b_ch > 0 ? b_ch : n_ch, 1, 2);
    std::size_t src_f = (b && b_count > 0) ? (b_count / static_cast<std::size_t>(src_ch)) : 0;

    // Resample and channel-map `b` to match `a`'s format
    std::vector<float> b_conv;
    const float* b_ptr = b;
    std::size_t bf = src_f;
    if (b && src_f > 0 && (src_sr != s_rate || src_ch != n_ch)) {
        double ratio = static_cast<double>(src_sr) / static_cast<double>(s_rate);
        bf = static_cast<std::size_t>(std::max(1.0, cfire::pmath::ceil_d(static_cast<double>(src_f) / ratio)));
        b_conv.assign(bf * static_cast<std::size_t>(n_ch), 0.0f);
        for (std::size_t f = 0; f < bf; ++f) {
            double src_pos = static_cast<double>(f) * ratio;
            std::size_t i0 = std::min(static_cast<std::size_t>(src_pos), src_f - 1);
            std::size_t i1 = std::min(i0 + 1, src_f - 1);
            float frac = static_cast<float>(src_pos - static_cast<double>(static_cast<std::size_t>(src_pos)));
            float sl = 0.0f, sr_v = 0.0f;
            if (src_ch == 1) {
                float v0 = safe_f(b[i0], 0.0f);
                float v1 = safe_f(b[i1], 0.0f);
                sl = v0 + (v1 - v0) * frac;
                sr_v = sl;
            } else {
                float l0 = safe_f(b[i0 * 2], 0.0f);
                float r0 = safe_f(b[i0 * 2 + 1], 0.0f);
                float l1 = safe_f(b[i1 * 2], 0.0f);
                float r1 = safe_f(b[i1 * 2 + 1], 0.0f);
                sl = l0 + (l1 - l0) * frac;
                sr_v = r0 + (r1 - r0) * frac;
            }
            if (n_ch == 2) {
                b_conv[f * 2] = sl;
                b_conv[f * 2 + 1] = sr_v;
            } else {
                b_conv[f] = 0.5f * (sl + sr_v);
            }
        }
        b_ptr = b_conv.data();
    }

    std::size_t xf = static_cast<std::size_t>(std::max(0.0f, safe_f(crossfade_sec, 0.0f) * static_cast<float>(s_rate)));
    xf = std::min(xf, std::min(af, bf));
    std::size_t total = af + bf - xf;
    if (total == 0) return;

    std::vector<float> out(total * static_cast<std::size_t>(n_ch), 0.0f);
    if (a && af > 0) {
        std::memcpy(out.data(), a, af * static_cast<std::size_t>(n_ch) * sizeof(float));
    }
    std::size_t b_start = af - xf;
    for (std::size_t f = 0; f < xf; ++f) {
        float t = static_cast<float>(f) / static_cast<float>(std::max<std::size_t>(1, xf));
        float ga = cfire::pmath::cos(t * (kPi * 0.5f));
        float gb = cfire::pmath::sin(t * (kPi * 0.5f));
        for (std::int32_t c = 0; c < n_ch; ++c) {
            std::size_t oi = (b_start + f) * static_cast<std::size_t>(n_ch) + static_cast<std::size_t>(c);
            std::size_t bi = f * static_cast<std::size_t>(n_ch) + static_cast<std::size_t>(c);
            out[oi] = out[oi] * ga + safe_f(b_ptr[bi], 0.0f) * gb;
        }
    }
    if (b_ptr && bf > xf) {
        std::memcpy(
            out.data() + af * static_cast<std::size_t>(n_ch),
            b_ptr + xf * static_cast<std::size_t>(n_ch),
            (bf - xf) * static_cast<std::size_t>(n_ch) * sizeof(float)
        );
    }
    *out_pcm = pack_f32_bytes(out);
}

void cfire_audio_wave_wrap_loop_out(
    const float* samples,
    size_t sample_count,
    int32_t sample_rate,
    int32_t channels,
    float loop_sec,
    cfire_owned_bytes* out_pcm
) {
    if (!out_pcm) return;
    *out_pcm = cfire_owned_bytes{nullptr, 0, 0};
    std::int32_t sr = std::clamp<int32_t>(sample_rate > 0 ? sample_rate : 48000, 8000, 96000);
    std::int32_t ch = std::clamp<int32_t>(channels > 0 ? channels : 2, 1, 2);
    double target_d = cfire::pmath::round_d(static_cast<double>(std::max(0.0f, safe_f(loop_sec, 0.0f))) * static_cast<double>(sr));
    std::size_t loop_frames = static_cast<std::size_t>(std::max(1.0, std::min(target_d, static_cast<double>(sr) * 120.0)));
    std::size_t in_frames = (samples && sample_count > 0) ? (sample_count / static_cast<std::size_t>(ch)) : 0;

    std::vector<float> out(loop_frames * static_cast<std::size_t>(ch), 0.0f);
    std::size_t copy_frames = std::min(in_frames, loop_frames);
    if (samples && copy_frames > 0) {
        std::memcpy(out.data(), samples, copy_frames * static_cast<std::size_t>(ch) * sizeof(float));
    }
    if (samples && in_frames > loop_frames) {
        for (std::size_t f = loop_frames; f < in_frames; ++f) {
            std::size_t df = f % loop_frames;
            for (std::int32_t c = 0; c < ch; ++c) {
                out[df * static_cast<std::size_t>(ch) + static_cast<std::size_t>(c)] +=
                    safe_f(samples[f * static_cast<std::size_t>(ch) + static_cast<std::size_t>(c)], 0.0f);
            }
        }
    }
    *out_pcm = pack_f32_bytes(out);
}

// ---------- Acoustic Instrument Synth Kernels ----------

void cfire_audio_synth_drum_out(
    int32_t kind,
    float pitch_hz,
    float pitch_drop,
    float sweep_ms,
    float decay_sec,
    float click,
    float tone,
    float snare_wire,
    float wire_hz,
    float metal,
    float drive,
    float room,
    float velocity,
    uint32_t seed,
    int32_t sample_rate,
    cfire_owned_bytes* out_pcm,
    int32_t* out_sr,
    int32_t* out_ch
) {
    std::int32_t sr = std::clamp<int32_t>(sample_rate, 8000, 96000);
    float fs = static_cast<float>(sr);
    float vel = std::clamp(safe_f(velocity, 0.9f), 0.05f, 1.0f);
    float dec = std::clamp(safe_f(decay_sec, 0.3f), 0.015f, 4.0f);
    float rm = std::clamp(safe_f(room, 0.08f), 0.0f, 1.0f);
    float tail = rm > 0.01f ? 0.18f + rm * 0.45f : 0.0f;
    std::size_t frames = static_cast<std::size_t>(std::max(64.0f, (dec + tail) * fs));
    std::vector<float> stereo(frames * 2, 0.0f);

    float base_hz = std::clamp(safe_f(pitch_hz, 55.0f), 25.0f, 6000.0f);
    float drop = std::clamp(safe_f(pitch_drop, 1.0f), 0.5f, 12.0f);
    float tau_pitch = std::max(0.002f, safe_f(sweep_ms, 35.0f) * 0.001f);
    float clk = std::clamp(safe_f(click, 0.25f), 0.0f, 1.0f);
    float tn = std::clamp(safe_f(tone, 0.5f), 0.0f, 1.0f);
    float wire = std::clamp(safe_f(snare_wire, 0.0f), 0.0f, 1.0f);
    float w_hz = std::clamp(safe_f(wire_hz, 2800.0f), 400.0f, fs * 0.42f);
    float mtl = std::clamp(safe_f(metal, 0.0f), 0.0f, 1.0f);
    float drv = std::clamp(safe_f(drive, 0.2f), 0.0f, 1.0f);

    NoiseGen ng{};
    ng.rng = seed != 0u ? seed : 0x4452554Du;
    Biquad body_lp{}, wire_bp{}, metal_hp{}, click_hp{};
    body_lp.configure(0, fs, 160.0f + tn * 4600.0f, 0.707f);
    wire_bp.configure(2, fs, w_hz, 1.15f);
    metal_hp.configure(1, fs, 4800.0f + tn * 3200.0f, 0.85f);
    click_hp.configure(1, fs, 1600.0f + tn * 2800.0f, 0.9f);

    // Classic 808/909 6-oscillator inharmonic metallic ratios
    constexpr std::array<float, 6> kMetalRatios = {1.0f, 1.342f, 1.231f, 1.653f, 1.952f, 2.152f};
    std::array<float, 6> metal_phases{};
    float phase = 0.0f;
    float phase2 = 0.0f;
    float sat_k = 1.0f + drv * 3.8f;

    for (std::size_t f = 0; f < frames; ++f) {
        float t = static_cast<float>(f) / fs;
        float body_env = cfire::pmath::exp(-t * (5.2f / dec));
        float cur_hz = base_hz * (1.0f + (drop - 1.0f) * cfire::pmath::exp(-t / tau_pitch));

        // Body oscillator + subtle modal overtone for toms/woodblock/rimshot/impact
        float body = cfire::pmath::sin(phase * kTwoPi);
        if (kind == 4 || kind == 7 || kind == 6 || kind == 9) { // Tom, Woodblock, Rimshot, Impact
            float over_ratio = (kind == 7) ? 2.756f : (kind == 6 ? 1.59f : 1.52f);
            float over_env = cfire::pmath::exp(-t * (9.5f / dec));
            body = body * 0.78f + cfire::pmath::sin(phase2 * kTwoPi) * 0.28f * over_env;
            phase2 += (cur_hz * over_ratio) / fs;
        }
        body = body_lp.process(body * body_env);
        phase += cur_hz / fs;

        // Sharp transient click/beater
        float click_env = cfire::pmath::exp(-t / 0.0045f);
        float click_sig = click_hp.process(ng.white()) * click_env * clk * 0.65f;

        // Snare wires or multi-tap clap burst
        float noise_sig = 0.0f;
        if (kind == 3) { // Clap multi-tap envelope (4 micro-bursts + tail)
            float c_env = 0.0f;
            for (int tap = 0; tap < 4; ++tap) {
                float dt = t - static_cast<float>(tap) * 0.011f;
                if (dt >= 0.0f) {
                    float tap_dec = (tap == 3) ? (dec * 0.65f) : 0.014f;
                    c_env += cfire::pmath::exp(-dt / std::max(0.004f, tap_dec)) * (tap == 3 ? 0.9f : 0.55f);
                }
            }
            noise_sig = wire_bp.process(ng.white()) * c_env * (0.45f + wire * 0.65f);
        } else if (wire > 0.001f || kind == 1 || kind == 8) { // Snare / Shaker
            float w_env = (kind == 8)
                ? cfire::pmath::sin(std::clamp(t / std::max(0.01f, dec * 0.3f), 0.0f, 1.0f) * kPi * 0.5f) * cfire::pmath::exp(-t * (6.0f / dec))
                : cfire::pmath::exp(-t * (6.5f / dec));
            float wn = (kind == 8) ? ng.pink() : ng.white();
            noise_sig = wire_bp.process(wn) * w_env * std::max(wire, kind == 8 ? 0.7f : 0.0f);
        }

        // Inharmonic metallic cluster (hats & cymbals)
        float metal_sig = 0.0f;
        if (mtl > 0.001f) {
            float m_sum = 0.0f;
            float m_base = std::max(240.0f, base_hz * 0.55f);
            for (int i = 0; i < 6; ++i) {
                auto ui = static_cast<std::size_t>(i);
                float mp = metal_phases[ui];
                m_sum += (mp < 0.5f ? 1.0f : -1.0f);
                metal_phases[ui] = mp + (m_base * kMetalRatios[ui]) / fs;
                if (metal_phases[ui] >= 1.0f) metal_phases[ui] -= 1.0f;
            }
            float m_env = cfire::pmath::exp(-t * (6.2f / dec));
            metal_sig = metal_hp.process(m_sum * 0.16f + ng.white() * 0.35f) * m_env * mtl;
        }

        float mix = (body * (1.0f - mtl * 0.75f) + click_sig + noise_sig + metal_sig) * vel;
        if (drv > 0.001f) mix = soft_clip_tanh(mix, sat_k);
        float out = soft_limit_sample(mix * 0.92f, 0.96f);
        stereo[f * 2] = out;
        stereo[f * 2 + 1] = out;
    }

    if (rm > 0.01f) {
        apply_reverb_inplace(stereo, sr, 0.25f + rm * 0.45f, 0.6f, 6.0f, 0.8f, rm * 0.35f);
    }
    apply_click_fade_stereo(stereo, sr, 0.8f, 6.0f);
    write_out_wave(stereo, sr, 2, out_pcm, out_sr, out_ch);
}

void cfire_audio_synth_key_out(
    int32_t material,
    float hz,
    float duration_sec,
    float velocity,
    float brightness,
    float inharmonicity,
    float hammer,
    float tine_fm,
    float decay_sec,
    float release_sec,
    float warmth,
    float detune_cents,
    float stereo_width,
    float reverb,
    uint32_t seed,
    int32_t sample_rate,
    cfire_owned_bytes* out_pcm,
    int32_t* out_sr,
    int32_t* out_ch
) {
    std::int32_t sr = std::clamp<int32_t>(sample_rate, 8000, 96000);
    float fs = static_cast<float>(sr);
    float f0 = std::clamp(safe_f(hz, 440.0f), 27.5f, fs * 0.28f);
    float dur = std::clamp(safe_f(duration_sec, 0.6f), 0.04f, 10.0f);
    float rel = std::clamp(safe_f(release_sec, 0.18f), 0.01f, 3.0f);
    float vel = std::clamp(safe_f(velocity, 0.85f), 0.05f, 1.0f);
    float br = std::clamp(safe_f(brightness, 0.55f), 0.05f, 1.0f);
    float inh = std::clamp(safe_f(inharmonicity, 0.15f), 0.0f, 1.0f);
    float ham = std::clamp(safe_f(hammer, 0.35f), 0.0f, 1.0f);
    float fm = std::clamp(safe_f(tine_fm, 0.0f), 0.0f, 1.0f);
    float dec = std::clamp(safe_f(decay_sec, 1.2f), 0.08f, 8.0f);
    float wm = std::clamp(safe_f(warmth, 0.45f), 0.0f, 1.0f);
    float det_ratio = cfire::pmath::pow(2.0f, std::clamp(safe_f(detune_cents, 4.0f), 0.0f, 35.0f) / 1200.0f);
    float width = std::clamp(safe_f(stereo_width, 0.4f), 0.0f, 1.0f);
    float rev = std::clamp(safe_f(reverb, 0.22f), 0.0f, 1.0f);

    float tail = rev > 0.01f ? 0.2f + rev * 0.5f : 0.0f;
    std::size_t note_frames = static_cast<std::size_t>(dur * fs);
    std::size_t frames = static_cast<std::size_t>((dur + rel + tail) * fs);
    std::vector<float> stereo(frames * 2, 0.0f);

    constexpr int kPartials = 12;
    std::array<float, kPartials> freqs_l{};
    std::array<float, kPartials> freqs_r{};
    std::array<float, kPartials> amps{};
    std::array<float, kPartials> dec_rates{};
    std::array<float, kPartials> ph_l{};
    std::array<float, kPartials> ph_r{};

    float B = inh * inh * 0.0028f;
    float vel_br = std::clamp(br * (0.55f + 0.65f * vel), 0.08f, 1.0f);
    int used_partials = 0;

    for (int i = 0; i < kPartials; ++i) {
        auto ui = static_cast<std::size_t>(i);
        float n = static_cast<float>(i + 1);
        float ratio = n;
        float amp = 0.0f;
        float rate = 1.0f;
        if (material == 2) { // Marimba (hollow wood bar: 1 : 4 : 10)
            if (i >= 4) break;
            constexpr std::array<float, 4> m_rat = {1.0f, 3.98f, 9.2f, 15.1f};
            constexpr std::array<float, 4> m_amp = {1.0f, 0.26f, 0.08f, 0.03f};
            ratio = m_rat[ui];
            amp = m_amp[ui] * (i == 0 ? 1.0f : vel_br);
            rate = (2.6f + n * 2.2f) / dec;
        } else if (material == 3) { // Kalimba
            if (i >= 5) break;
            constexpr std::array<float, 5> k_rat = {1.0f, 5.95f, 11.9f, 2.0f, 3.0f};
            constexpr std::array<float, 5> k_amp = {1.0f, 0.28f, 0.09f, 0.20f, 0.08f};
            ratio = k_rat[ui];
            amp = k_amp[ui] * (i == 0 ? 1.0f : vel_br);
            rate = (2.2f + n * 1.4f) / dec;
        } else if (material == 4 || material == 5) { // GlassBell / MetalChime
            constexpr std::array<float, 8> b_rat = {1.0f, 2.0f, 2.756f, 4.07f, 5.404f, 6.18f, 8.21f, 9.7f};
            if (i >= 8) break;
            ratio = b_rat[ui] * (1.0f + inh * 0.02f * n);
            amp = cfire::pmath::pow(0.68f, n - 1.0f) * (i == 0 ? 1.0f : (0.5f + 0.7f * vel_br));
            rate = (1.6f + n * (material == 4 ? 0.55f : 0.85f)) / dec;
        } else if (material == 6) { // Hammond-style Organ drawbars (sustained)
            if (i >= 9) break;
            constexpr std::array<float, 9> o_rat = {0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 8.0f};
            constexpr std::array<float, 9> o_amp = {0.55f, 1.0f, 0.45f, 0.72f, 0.36f, 0.52f, 0.22f, 0.28f, 0.20f};
            ratio = o_rat[ui];
            amp = o_amp[ui] * (i <= 1 ? 1.0f : vel_br);
            rate = 0.04f;
        } else if (material == 1) { // ElectricTine (Rhodes-like warm fundamental + bell overtones)
            if (i >= 6) break;
            ratio = n * std::sqrt(1.0f + B * 0.5f * n * n);
            amp = cfire::pmath::pow(0.45f, n - 1.0f) * (i == 0 ? 1.0f : vel_br * 0.7f);
            rate = (1.8f + n * 1.15f) / dec;
        } else { // AcousticPiano (stretched harmonics)
            ratio = n * std::sqrt(1.0f + B * n * n);
            amp = cfire::pmath::pow(0.56f + vel_br * 0.24f, n - 1.0f) * (1.0f / cfire::pmath::pow(n, 0.45f));
            rate = (1.7f + n * (0.9f + (1.0f - vel_br) * 0.8f)) / dec;
        }
        float pf = f0 * ratio;
        if (pf >= fs * 0.45f) continue;
        freqs_l[static_cast<std::size_t>(used_partials)] = pf * (1.0f / std::sqrt(det_ratio));
        freqs_r[static_cast<std::size_t>(used_partials)] = pf * std::sqrt(det_ratio);
        amps[static_cast<std::size_t>(used_partials)] = amp;
        dec_rates[static_cast<std::size_t>(used_partials)] = rate;
        ++used_partials;
    }

    NoiseGen ng{};
    ng.rng = seed != 0u ? seed : 0x4B455953u;
    // Seed subtle deterministic initial phase offsets so repeated takes vary organically
    if (seed != 0u && seed != 1u) {
        for (int i = 0; i < used_partials; ++i) {
            auto ui = static_cast<std::size_t>(i);
            ph_l[ui] = std::abs(ng.white()) * 0.06f;
            ph_r[ui] = std::abs(ng.white()) * 0.06f;
        }
    }
    Biquad ham_bp{}, warm_ls_l{}, warm_ls_r{};
    ham_bp.configure(2, fs, std::clamp(800.0f + vel_br * 3200.0f, 300.0f, 7000.0f), 1.3f);
    warm_ls_l.configure(5, fs, 260.0f, 0.707f, wm * 5.0f);
    warm_ls_r.configure(5, fs, 260.0f, 0.707f, wm * 5.0f);

    float fm_ph = 0.0f;
    float car_ph = 0.0f;
    float fm_ratio = (material == 1) ? 7.0f : (material == 4 ? 3.5f : 2.0f);
    float trem_ph = 0.0f;
    float sat_k = 1.0f + wm * 1.4f;
    float norm_scale = 0.34f * vel;

    for (std::size_t f = 0; f < frames; ++f) {
        float t = static_cast<float>(f) / fs;
        float rel_env = 1.0f;
        if (f > note_frames) {
            float rt = static_cast<float>(f - note_frames) / fs;
            rel_env = cfire::pmath::exp(-rt * (5.5f / rel));
        }
        float atk = (t < 0.0025f) ? (t / 0.0025f) : 1.0f;

        float sum_l = 0.0f;
        float sum_r = 0.0f;
        for (int i = 0; i < used_partials; ++i) {
            auto ui = static_cast<std::size_t>(i);
            float e = cfire::pmath::exp(-t * dec_rates[ui]);
            sum_l += cfire::pmath::sin(ph_l[ui] * kTwoPi) * amps[ui] * e;
            sum_r += cfire::pmath::sin(ph_r[ui] * kTwoPi) * amps[ui] * e;
            ph_l[ui] += freqs_l[ui] / fs;
            ph_r[ui] += freqs_r[ui] / fs;
            if (ph_l[ui] >= 1.0f) ph_l[ui] -= 1.0f;
            if (ph_r[ui] >= 1.0f) ph_r[ui] -= 1.0f;
        }

        // FM tine shimmer (Rhodes/bell)
        if (fm > 0.001f) {
            float fm_env = cfire::pmath::exp(-t * (6.5f / dec));
            float mod = cfire::pmath::sin(fm_ph * kTwoPi) * (fm * 3.2f * vel_br * fm_env);
            float tine = cfire::pmath::sin(car_ph * kTwoPi + mod) * fm * 0.45f * fm_env;
            sum_l += tine;
            sum_r += tine;
            fm_ph += (f0 * fm_ratio) / fs;
            car_ph += f0 / fs;
            if (fm_ph >= 1.0f) fm_ph -= 1.0f;
            if (car_ph >= 1.0f) car_ph -= 1.0f;
        }

        // Hammer / mallet strike transient
        float h_sig = 0.0f;
        if (ham > 0.001f && t < 0.035f) {
            float h_env = cfire::pmath::exp(-t / 0.0045f);
            h_sig = ham_bp.process(ng.pink()) * ham * h_env * 1.1f;
        }

        float mid = 0.5f * (sum_l + sum_r) + h_sig;
        float side = 0.5f * (sum_l - sum_r) * (0.4f + width * 1.4f);
        if (material == 1) { // Gentle classic Rhodes stereo tremolo
            float lfo = cfire::pmath::sin(trem_ph * kTwoPi) * 0.14f;
            side += mid * lfo;
            trem_ph += 4.2f / fs;
        }

        float ol = warm_ls_l.process((mid + side) * norm_scale * atk * rel_env);
        float or_ = warm_ls_r.process((mid - side) * norm_scale * atk * rel_env);
        if (wm > 0.01f) {
            ol = soft_clip_tanh(ol, sat_k);
            or_ = soft_clip_tanh(or_, sat_k);
        }
        stereo[f * 2] = soft_limit_sample(ol, 0.96f);
        stereo[f * 2 + 1] = soft_limit_sample(or_, 0.96f);
    }

    if (rev > 0.01f) {
        apply_reverb_inplace(stereo, sr, 0.35f + rev * 0.5f, 0.52f, 12.0f, 0.85f, rev * 0.4f);
    }
    apply_click_fade_stereo(stereo, sr, 1.5f, 8.0f);
    write_out_wave(stereo, sr, 2, out_pcm, out_sr, out_ch);
}

void cfire_audio_synth_pluck_out(
    float hz,
    float duration_sec,
    float velocity,
    float pick_position,
    float damping,
    float brightness,
    float body_resonance,
    float body_hz,
    float decay_sec,
    float stereo_width,
    float reverb,
    uint32_t seed,
    int32_t sample_rate,
    cfire_owned_bytes* out_pcm,
    int32_t* out_sr,
    int32_t* out_ch
) {
    std::int32_t sr = std::clamp<int32_t>(sample_rate, 8000, 96000);
    float fs = static_cast<float>(sr);
    float f0 = std::clamp(safe_f(hz, 220.0f), 28.0f, fs * 0.22f);
    float dur = std::clamp(safe_f(duration_sec, 0.8f), 0.05f, 10.0f);
    float rev = std::clamp(safe_f(reverb, 0.18f), 0.0f, 1.0f);
    float width = std::clamp(safe_f(stereo_width, 0.3f), 0.0f, 1.0f);
    float tail = rev > 0.01f ? 0.18f + rev * 0.45f : 0.0f;
    std::size_t frames = static_cast<std::size_t>((dur + tail) * fs);
    std::vector<float> stereo(frames * 2, 0.0f);

    KarplusString s_l{}, s_r{};
    s_l.trigger(fs, f0 * 0.999f, velocity, pick_position, damping, brightness, body_resonance, body_hz, seed != 0u ? seed : 0x504C5543u);
    s_r.trigger(fs, f0 * 1.001f, velocity, std::clamp(pick_position + 0.02f, 0.05f, 0.5f), damping, brightness, body_resonance, body_hz * 1.06f, (seed != 0u ? seed : 0x504C5543u) ^ 0x9E37u);

    float dec = std::clamp(safe_f(decay_sec, 1.4f), 0.05f, 10.0f);
    for (std::size_t f = 0; f < frames; ++f) {
        float l = s_l.step(dec, fs, f0);
        float r = s_r.step(dec, fs, f0);
        float mid = 0.5f * (l + r);
        float side = 0.5f * (l - r) * width;
        stereo[f * 2] = soft_limit_sample((mid + side) * 0.82f, 0.96f);
        stereo[f * 2 + 1] = soft_limit_sample((mid - side) * 0.82f, 0.96f);
    }

    if (rev > 0.01f) {
        apply_reverb_inplace(stereo, sr, 0.32f + rev * 0.45f, 0.55f, 10.0f, 0.82f, rev * 0.38f);
    }
    apply_click_fade_stereo(stereo, sr, 1.0f, 12.0f);
    write_out_wave(stereo, sr, 2, out_pcm, out_sr, out_ch);
}

void cfire_audio_synth_voice_out(
    int32_t vowel_from,
    int32_t vowel_to,
    float hz,
    float duration_sec,
    float velocity,
    float formant_shift,
    float breathiness,
    float vibrato_hz,
    float vibrato_cents,
    int32_t unison,
    float attack_sec,
    float release_sec,
    float reverb,
    uint32_t seed,
    int32_t sample_rate,
    cfire_owned_bytes* out_pcm,
    int32_t* out_sr,
    int32_t* out_ch
) {
    std::int32_t sr = std::clamp<int32_t>(sample_rate, 8000, 96000);
    float fs = static_cast<float>(sr);
    float f0 = std::clamp(safe_f(hz, 261.63f), 55.0f, 1400.0f);
    float dur = std::clamp(safe_f(duration_sec, 0.8f), 0.04f, 10.0f);
    float atk = std::clamp(safe_f(attack_sec, 0.06f), 0.004f, 2.0f);
    float rel = std::clamp(safe_f(release_sec, 0.22f), 0.01f, 3.0f);
    float vel = std::clamp(safe_f(velocity, 0.85f), 0.05f, 1.0f);
    float shift = std::clamp(safe_f(formant_shift, 1.0f), 0.45f, 2.2f);
    float breath = std::clamp(safe_f(breathiness, 0.18f), 0.0f, 1.0f);
    float vib_hz = std::clamp(safe_f(vibrato_hz, 5.2f), 0.5f, 14.0f);
    float vib_c = std::clamp(safe_f(vibrato_cents, 18.0f), 0.0f, 80.0f);
    std::int32_t uni = std::clamp<int32_t>(unison, 1, 5);
    float rev = std::clamp(safe_f(reverb, 0.3f), 0.0f, 1.0f);

    float tail = rev > 0.01f ? 0.2f + rev * 0.5f : 0.0f;
    std::size_t note_frames = static_cast<std::size_t>(dur * fs);
    std::size_t frames = static_cast<std::size_t>((dur + rel + tail) * fs);
    std::vector<float> stereo(frames * 2, 0.0f);

    FormantDef f_start = vowel_formants(vowel_from);
    FormantDef f_end = vowel_formants(vowel_to);
    std::array<Biquad, 4> fb_l{};
    std::array<Biquad, 4> fb_r{};
    for (int i = 0; i < 4; ++i) {
        auto ui = static_cast<std::size_t>(i);
        fb_l[ui].configure(2, fs, f_start.freq[ui] * shift, f_start.q[ui]);
        fb_r[ui].configure(2, fs, f_start.freq[ui] * shift, f_start.q[ui]);
    }

    std::array<float, 5> phases{};
    std::array<float, 5> detune_mul{};
    std::array<float, 5> pan_l{};
    std::array<float, 5> pan_r{};
    for (int v = 0; v < uni; ++v) {
        float off = (uni == 1) ? 0.0f : (static_cast<float>(v) / static_cast<float>(uni - 1) - 0.5f) * 2.0f;
        detune_mul[static_cast<std::size_t>(v)] = cfire::pmath::pow(2.0f, (off * 11.0f) / 1200.0f);
        float angle = (off * 0.65f + 1.0f) * (kPi * 0.25f);
        pan_l[static_cast<std::size_t>(v)] = cfire::pmath::cos(angle) * 1.41421356f;
        pan_r[static_cast<std::size_t>(v)] = cfire::pmath::sin(angle) * 1.41421356f;
        phases[static_cast<std::size_t>(v)] = static_cast<float>(v) * 0.21f;
    }

    NoiseGen ng{};
    ng.rng = seed != 0u ? seed : 0x564F4943u;
    float vib_ph = 0.0f;
    float inv_uni = 1.0f / std::sqrt(static_cast<float>(uni));

    for (std::size_t f = 0; f < frames; ++f) {
        float t = static_cast<float>(f) / fs;
        float norm_t = std::clamp(t / std::max(0.01f, dur), 0.0f, 1.0f);
        if ((f & 31u) == 0u) {
            for (int i = 0; i < 4; ++i) {
                auto ui = static_cast<std::size_t>(i);
                float ff = (f_start.freq[ui] + (f_end.freq[ui] - f_start.freq[ui]) * norm_t) * shift;
                float fq = f_start.q[ui] + (f_end.q[ui] - f_start.q[ui]) * norm_t;
                fb_l[ui].configure(2, fs, ff, fq);
                fb_r[ui].configure(2, fs, ff, fq);
            }
        }

        float vib_ramp = std::clamp(t / 0.14f, 0.0f, 1.0f);
        float vib_mul = cfire::pmath::pow(2.0f, (cfire::pmath::sin(vib_ph * kTwoPi) * vib_c * vib_ramp) / 1200.0f);
        vib_ph += vib_hz / fs;

        float src_l = 0.0f;
        float src_r = 0.0f;
        for (int v = 0; v < uni; ++v) {
            auto uv = static_cast<std::size_t>(v);
            float dt = (f0 * detune_mul[uv] * vib_mul) / fs;
            // Warm glottal pulse (band-limited saw + gentle fundamental reinforcement)
            float glot = ng.sample_osc(2, phases[uv], dt) * 0.65f + cfire::pmath::sin(phases[uv] * kTwoPi) * 0.35f;
            src_l += glot * pan_l[uv];
            src_r += glot * pan_r[uv];
            phases[uv] += dt;
            if (phases[uv] >= 1.0f) phases[uv] -= 1.0f;
        }
        src_l *= inv_uni;
        src_r *= inv_uni;

        float air = ng.pink() * breath * 0.9f;
        src_l = src_l * (1.0f - breath * 0.45f) + air;
        src_r = src_r * (1.0f - breath * 0.45f) + air;

        float fl = 0.0f, fr = 0.0f;
        for (int i = 0; i < 4; ++i) {
            auto ui = static_cast<std::size_t>(i);
            float amp = f_start.amp[ui] + (f_end.amp[ui] - f_start.amp[ui]) * norm_t;
            fl += fb_l[ui].process(src_l) * amp;
            fr += fb_r[ui].process(src_r) * amp;
        }

        float env = 1.0f;
        if (t < atk) env = 0.5f - 0.5f * cfire::pmath::cos(kPi * (t / atk));
        if (f > note_frames) {
            float rt = static_cast<float>(f - note_frames) / fs;
            env *= cfire::pmath::exp(-rt * (5.5f / rel));
        }
        stereo[f * 2] = soft_limit_sample(fl * 1.15f * vel * env, 0.96f);
        stereo[f * 2 + 1] = soft_limit_sample(fr * 1.15f * vel * env, 0.96f);
    }

    if (rev > 0.01f) {
        apply_reverb_inplace(stereo, sr, 0.42f + rev * 0.48f, 0.5f, 16.0f, 0.9f, rev * 0.45f);
    }
    apply_click_fade_stereo(stereo, sr, 2.0f, 10.0f);
    write_out_wave(stereo, sr, 2, out_pcm, out_sr, out_ch);
}

void cfire_audio_synth_analog_fm_out(
    int32_t wave_kind,
    float hz,
    float duration_sec,
    float velocity,
    float sub_level,
    int32_t unison,
    float detune_cents,
    float fm_ratio,
    float fm_index,
    float cutoff_hz,
    float filter_env_hz,
    float resonance,
    float attack_sec,
    float decay_sec,
    float sustain,
    float release_sec,
    float drive,
    float reverb,
    uint32_t seed,
    int32_t sample_rate,
    cfire_owned_bytes* out_pcm,
    int32_t* out_sr,
    int32_t* out_ch
) {
    std::int32_t sr = std::clamp<int32_t>(sample_rate, 8000, 96000);
    float fs = static_cast<float>(sr);
    float f0 = std::clamp(safe_f(hz, 220.0f), 20.0f, fs * 0.35f);
    float dur = std::clamp(safe_f(duration_sec, 0.5f), 0.03f, 10.0f);
    float vel = std::clamp(safe_f(velocity, 0.85f), 0.05f, 1.0f);
    float sub = std::clamp(safe_f(sub_level, 0.0f), 0.0f, 1.0f);
    std::int32_t uni = std::clamp<int32_t>(unison, 1, 7);
    float det = std::clamp(safe_f(detune_cents, 12.0f), 0.0f, 50.0f);
    float fmr = std::clamp(safe_f(fm_ratio, 2.0f), 0.25f, 16.0f);
    float fmi = std::clamp(safe_f(fm_index, 0.0f), 0.0f, 10.0f);
    float cut = std::clamp(safe_f(cutoff_hz, 1600.0f), 40.0f, fs * 0.42f);
    float fenv = std::clamp(safe_f(filter_env_hz, 0.0f), 0.0f, fs * 0.4f);
    float res = std::clamp(safe_f(resonance, 1.0f), 0.4f, 10.0f);
    float atk = std::clamp(safe_f(attack_sec, 0.01f), 0.002f, 3.0f);
    float dec = std::clamp(safe_f(decay_sec, 0.22f), 0.005f, 4.0f);
    float sus = std::clamp(safe_f(sustain, 0.45f), 0.0f, 1.0f);
    float rel = std::clamp(safe_f(release_sec, 0.2f), 0.008f, 4.0f);
    float drv = std::clamp(safe_f(drive, 0.15f), 0.0f, 1.0f);
    float rev = std::clamp(safe_f(reverb, 0.15f), 0.0f, 1.0f);

    float tail = rev > 0.01f ? 0.18f + rev * 0.45f : 0.0f;
    std::size_t note_frames = static_cast<std::size_t>(dur * fs);
    std::size_t frames = static_cast<std::size_t>((dur + rel + tail) * fs);
    std::vector<float> stereo(frames * 2, 0.0f);

    std::array<float, 7> phases{};
    std::array<float, 7> det_mul{};
    std::array<float, 7> pan_l{};
    std::array<float, 7> pan_r{};
    for (int v = 0; v < uni; ++v) {
        float off = (uni == 1) ? 0.0f : (static_cast<float>(v) / static_cast<float>(uni - 1) - 0.5f) * 2.0f;
        det_mul[static_cast<std::size_t>(v)] = cfire::pmath::pow(2.0f, (off * det) / 1200.0f);
        float angle = (off * 0.72f + 1.0f) * (kPi * 0.25f);
        pan_l[static_cast<std::size_t>(v)] = cfire::pmath::cos(angle) * 1.41421356f;
        pan_r[static_cast<std::size_t>(v)] = cfire::pmath::sin(angle) * 1.41421356f;
        phases[static_cast<std::size_t>(v)] = static_cast<float>(v) * 0.137f;
    }

    NoiseGen ng{};
    ng.rng = seed != 0u ? seed : 0x53594E54u;
    SvFilter svf_l{}, svf_r{};
    float sub_ph = 0.0f;
    float mod_ph = 0.0f;
    float inv_uni = 1.0f / std::sqrt(static_cast<float>(uni));
    float sat_k = 1.0f + drv * 3.5f;
    float rel_level = sus;

    for (std::size_t f = 0; f < frames; ++f) {
        float t = static_cast<float>(f) / fs;
        bool releasing = f > note_frames;
        float rt = releasing ? (static_cast<float>(f - note_frames) / fs) : 0.0f;
        if (!releasing) {
            rel_level = adsr_eval(t, atk, dec, sus, rel, false, sus, 0.0f);
        }
        float env = adsr_eval(t, atk, dec, sus, rel, releasing, rel_level, rt);

        float mod = 0.0f;
        if (fmi > 0.001f) {
            float fm_e = cfire::pmath::exp(-t * (4.0f / std::max(0.05f, dec)));
            mod = cfire::pmath::sin(mod_ph * kTwoPi) * fmi * fm_e;
            mod_ph += (f0 * fmr) / fs;
            if (mod_ph >= 1.0f) mod_ph -= 1.0f;
        }

        float sl = 0.0f, sr_v = 0.0f;
        for (int v = 0; v < uni; ++v) {
            auto uv = static_cast<std::size_t>(v);
            float dt = (f0 * det_mul[uv]) / fs;
            float p_mod = phases[uv] + mod * (1.0f / kTwoPi);
            float osc = ng.sample_osc(wave_kind, p_mod, dt);
            sl += osc * pan_l[uv];
            sr_v += osc * pan_r[uv];
            phases[uv] += dt;
            if (phases[uv] >= 1.0f) phases[uv] -= 1.0f;
        }
        sl *= inv_uni * 0.6f;
        sr_v *= inv_uni * 0.6f;

        if (sub > 0.001f) {
            float sub_s = cfire::pmath::sin(sub_ph * kTwoPi) * sub * 0.55f;
            sl += sub_s;
            sr_v += sub_s;
            sub_ph += (f0 * 0.5f) / fs;
            if (sub_ph >= 1.0f) sub_ph -= 1.0f;
        }

        float fc = cut + fenv * env * (0.4f + 0.6f * vel);
        sl = svf_l.process_lp(sl, fs, fc, res) * env * vel;
        sr_v = svf_r.process_lp(sr_v, fs, fc, res) * env * vel;
        if (drv > 0.001f) {
            sl = soft_clip_tanh(sl, sat_k);
            sr_v = soft_clip_tanh(sr_v, sat_k);
        }
        stereo[f * 2] = soft_limit_sample(sl, 0.96f);
        stereo[f * 2 + 1] = soft_limit_sample(sr_v, 0.96f);
    }

    if (rev > 0.01f) {
        apply_reverb_inplace(stereo, sr, 0.35f + rev * 0.45f, 0.52f, 12.0f, 0.85f, rev * 0.38f);
    }
    apply_click_fade_stereo(stereo, sr, 1.5f, 8.0f);
    write_out_wave(stereo, sr, 2, out_pcm, out_sr, out_ch);
}

// ---------- Real-Time PolySynth Engine ----------

cfire_audio_polysynth_t cfire_audio_polysynth_create(int32_t sample_rate, int32_t max_voices) {
    return new cfire_audio_polysynth_s(sample_rate, max_voices);
}

void cfire_audio_polysynth_release(cfire_audio_polysynth_t ps) {
    if (ps && ps->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        delete ps;
    }
}

void cfire_audio_polysynth_set_synth(
    cfire_audio_polysynth_t ps,
    int32_t wave_kind,
    float sub_level,
    int32_t unison,
    float detune_cents,
    float fm_ratio,
    float fm_index,
    float cutoff_hz,
    float filter_env_hz,
    float resonance,
    float attack_sec,
    float decay_sec,
    float sustain,
    float release_sec,
    float drive,
    float reverb_wet
) {
    if (!ps) return;
    std::lock_guard<std::mutex> lock(ps->mtx);
    auto& p = ps->current_patch;
    p.mode = 0;
    p.wave_kind = std::clamp<int32_t>(wave_kind, 0, 6);
    p.sub_level = std::clamp(safe_f(sub_level, 0.0f), 0.0f, 1.0f);
    p.unison = std::clamp<int32_t>(unison, 1, 7);
    p.detune_cents = std::clamp(safe_f(detune_cents, 10.0f), 0.0f, 50.0f);
    p.fm_ratio = std::clamp(safe_f(fm_ratio, 2.0f), 0.25f, 16.0f);
    p.fm_index = std::clamp(safe_f(fm_index, 0.0f), 0.0f, 10.0f);
    p.cutoff_hz = std::clamp(safe_f(cutoff_hz, 1600.0f), 40.0f, static_cast<float>(ps->sr) * 0.42f);
    p.filter_env_hz = std::clamp(safe_f(filter_env_hz, 0.0f), 0.0f, static_cast<float>(ps->sr) * 0.4f);
    p.resonance = std::clamp(safe_f(resonance, 1.0f), 0.4f, 10.0f);
    p.attack_sec = std::clamp(safe_f(attack_sec, 0.01f), 0.002f, 3.0f);
    p.decay_sec = std::clamp(safe_f(decay_sec, 0.22f), 0.005f, 4.0f);
    p.sustain = std::clamp(safe_f(sustain, 0.45f), 0.0f, 1.0f);
    p.release_sec = std::clamp(safe_f(release_sec, 0.2f), 0.008f, 4.0f);
    p.drive = std::clamp(safe_f(drive, 0.15f), 0.0f, 1.0f);
    p.reverb_send = std::clamp(safe_f(reverb_wet, 0.15f), 0.0f, 1.0f);
}

void cfire_audio_polysynth_set_key(
    cfire_audio_polysynth_t ps,
    int32_t material,
    float brightness,
    float inharmonicity,
    float hammer,
    float tine_fm,
    float decay_sec,
    float release_sec,
    float warmth,
    float detune_cents,
    float stereo_width,
    float reverb_wet
) {
    if (!ps) return;
    std::lock_guard<std::mutex> lock(ps->mtx);
    auto& p = ps->current_patch;
    p.mode = 1;
    p.key_material = std::clamp<int32_t>(material, 0, 6);
    p.key_brightness = std::clamp(safe_f(brightness, 0.55f), 0.05f, 1.0f);
    p.key_inharm = std::clamp(safe_f(inharmonicity, 0.15f), 0.0f, 1.0f);
    p.key_hammer = std::clamp(safe_f(hammer, 0.35f), 0.0f, 1.0f);
    p.key_tine_fm = std::clamp(safe_f(tine_fm, 0.0f), 0.0f, 1.0f);
    p.key_decay = std::clamp(safe_f(decay_sec, 1.1f), 0.08f, 8.0f);
    p.key_release = std::clamp(safe_f(release_sec, 0.18f), 0.01f, 3.0f);
    p.key_warmth = std::clamp(safe_f(warmth, 0.45f), 0.0f, 1.0f);
    p.key_detune = std::clamp(safe_f(detune_cents, 4.0f), 0.0f, 35.0f);
    p.key_width = std::clamp(safe_f(stereo_width, 0.4f), 0.0f, 1.0f);
    p.reverb_send = std::clamp(safe_f(reverb_wet, 0.22f), 0.0f, 1.0f);
}

void cfire_audio_polysynth_set_voice(
    cfire_audio_polysynth_t ps,
    int32_t vowel,
    float formant_shift,
    float breathiness,
    float vibrato_hz,
    float vibrato_cents,
    int32_t unison,
    float attack_sec,
    float release_sec,
    float reverb_wet
) {
    if (!ps) return;
    std::lock_guard<std::mutex> lock(ps->mtx);
    auto& p = ps->current_patch;
    p.mode = 2;
    p.voice_vowel = std::clamp<int32_t>(vowel, 0, 5);
    p.voice_formant_shift = std::clamp(safe_f(formant_shift, 1.0f), 0.45f, 2.2f);
    p.voice_breath = std::clamp(safe_f(breathiness, 0.18f), 0.0f, 1.0f);
    p.voice_vib_hz = std::clamp(safe_f(vibrato_hz, 5.2f), 0.5f, 14.0f);
    p.voice_vib_cents = std::clamp(safe_f(vibrato_cents, 16.0f), 0.0f, 80.0f);
    p.voice_unison = std::clamp<int32_t>(unison, 1, 5);
    p.voice_attack = std::clamp(safe_f(attack_sec, 0.08f), 0.004f, 2.0f);
    p.voice_release = std::clamp(safe_f(release_sec, 0.25f), 0.01f, 3.0f);
    p.reverb_send = std::clamp(safe_f(reverb_wet, 0.3f), 0.0f, 1.0f);
}

void cfire_audio_polysynth_set_pluck(
    cfire_audio_polysynth_t ps,
    float pick_position,
    float damping,
    float brightness,
    float body_resonance,
    float body_hz,
    float decay_sec,
    float stereo_width,
    float reverb_wet
) {
    if (!ps) return;
    std::lock_guard<std::mutex> lock(ps->mtx);
    auto& p = ps->current_patch;
    p.mode = 3;
    p.pluck_pick = std::clamp(safe_f(pick_position, 0.22f), 0.05f, 0.5f);
    p.pluck_damping = std::clamp(safe_f(damping, 0.45f), 0.02f, 0.92f);
    p.pluck_bright = std::clamp(safe_f(brightness, 0.6f), 0.05f, 1.0f);
    p.pluck_body_res = std::clamp(safe_f(body_resonance, 0.4f), 0.0f, 1.0f);
    p.pluck_body_hz = std::clamp(safe_f(body_hz, 190.0f), 60.0f, 1200.0f);
    p.pluck_decay = std::clamp(safe_f(decay_sec, 1.3f), 0.05f, 10.0f);
    p.pluck_width = std::clamp(safe_f(stereo_width, 0.3f), 0.0f, 1.0f);
    p.reverb_send = std::clamp(safe_f(reverb_wet, 0.18f), 0.0f, 1.0f);
}

void cfire_audio_polysynth_set_drum(
    cfire_audio_polysynth_t ps,
    int32_t kind,
    float pitch_hz,
    float pitch_drop,
    float sweep_ms,
    float decay_sec,
    float click,
    float tone,
    float snare_wire,
    float wire_hz,
    float metal,
    float drive,
    float room
) {
    if (!ps) return;
    std::lock_guard<std::mutex> lock(ps->mtx);
    auto& p = ps->current_patch;
    p.mode = 4;
    p.drum_kind = std::clamp<int32_t>(kind, 0, 9);
    p.drum_pitch_hz = std::clamp(safe_f(pitch_hz, 55.0f), 25.0f, 6000.0f);
    p.drum_pitch_drop = std::clamp(safe_f(pitch_drop, 1.0f), 0.5f, 12.0f);
    p.drum_sweep_ms = std::clamp(safe_f(sweep_ms, 35.0f), 2.0f, 500.0f);
    p.drum_decay_sec = std::clamp(safe_f(decay_sec, 0.3f), 0.015f, 4.0f);
    p.drum_click = std::clamp(safe_f(click, 0.25f), 0.0f, 1.0f);
    p.drum_tone = std::clamp(safe_f(tone, 0.5f), 0.0f, 1.0f);
    p.drum_snare_wire = std::clamp(safe_f(snare_wire, 0.0f), 0.0f, 1.0f);
    p.drum_wire_hz = std::clamp(safe_f(wire_hz, 2800.0f), 400.0f, static_cast<float>(ps->sr) * 0.42f);
    p.drum_metal = std::clamp(safe_f(metal, 0.0f), 0.0f, 1.0f);
    p.drum_drive = std::clamp(safe_f(drive, 0.2f), 0.0f, 1.0f);
    p.drum_room = std::clamp(safe_f(room, 0.08f), 0.0f, 1.0f);
    p.reverb_send = std::clamp(p.drum_room * 0.35f, 0.0f, 1.0f);
}

void cfire_audio_polysynth_set_pitch_bend(cfire_audio_polysynth_t ps, float semitones) {
    if (!ps) return;
    std::lock_guard<std::mutex> lock(ps->mtx);
    ps->pitch_bend_semis = std::clamp(safe_f(semitones, 0.0f), -24.0f, 24.0f);
}

void cfire_audio_polysynth_set_sustain_pedal(cfire_audio_polysynth_t ps, bool down) {
    if (!ps) return;
    std::lock_guard<std::mutex> lock(ps->mtx);
    ps->sustain_pedal = down;
    if (!down) {
        for (auto& v : ps->voices) {
            if (v.active && v.sustained && !v.releasing) {
                v.sustained = false;
                v.releasing = true;
                v.rel_t = 0.0f;
                v.rel_level = std::max(0.001f, v.last_env);
            }
        }
    }
}

void cfire_audio_polysynth_set_volume(cfire_audio_polysynth_t ps, float volume) {
    if (!ps) return;
    std::lock_guard<std::mutex> lock(ps->mtx);
    ps->master_volume = std::clamp(safe_f(volume, 1.0f), 0.0f, 2.0f);
}

void cfire_audio_polysynth_set_reverb(
    cfire_audio_polysynth_t ps,
    float room,
    float damp,
    float predelay_ms,
    float width,
    float wet
) {
    if (!ps) return;
    std::lock_guard<std::mutex> lock(ps->mtx);
    ps->master_reverb_override = true;
    ps->master_reverb_wet = std::clamp(safe_f(wet, 0.2f), 0.0f, 1.0f);
    ps->reverb.configure(ps->sr, room, damp, predelay_ms, width, ps->master_reverb_wet);
}

void cfire_audio_polysynth_note_on(cfire_audio_polysynth_t ps, int32_t voice_id, float hz, float velocity) {
    if (!ps) return;
    std::lock_guard<std::mutex> lock(ps->mtx);
    float freq = std::clamp(safe_f(hz, 440.0f), 20.0f, static_cast<float>(ps->sr) * 0.35f);
    float vel = std::clamp(safe_f(velocity, 0.85f), 0.02f, 1.0f);

    // Choose: matching id -> inactive -> oldest releasing -> oldest active
    std::size_t slot = 0;
    bool found = false;
    for (std::size_t i = 0; i < ps->voices.size(); ++i) {
        if (ps->voices[i].active && ps->voices[i].id == voice_id) {
            slot = i;
            found = true;
            break;
        }
    }
    if (!found) {
        for (std::size_t i = 0; i < ps->voices.size(); ++i) {
            if (!ps->voices[i].active) {
                slot = i;
                found = true;
                break;
            }
        }
    }
    if (!found) {
        std::uint64_t best_age = UINT64_MAX;
        bool picked_rel = false;
        for (std::size_t i = 0; i < ps->voices.size(); ++i) {
            const auto& v = ps->voices[i];
            if (v.releasing && (!picked_rel || v.age < best_age)) {
                picked_rel = true;
                best_age = v.age;
                slot = i;
            } else if (!picked_rel && v.age < best_age) {
                best_age = v.age;
                slot = i;
            }
        }
    }

    auto& v = ps->voices[slot];
    v.active = true;
    v.releasing = false;
    v.sustained = false;
    v.id = voice_id;
    v.age = ps->next_age++;
    v.patch = ps->current_patch;
    v.hz = (v.patch.mode == 4) ? v.patch.drum_pitch_hz : freq;
    v.vel = vel;
    v.env_t = 0.0f;
    v.rel_t = 0.0f;
    v.rel_level = 0.0f;
    v.last_env = 0.0f;
    v.phases.fill(0.0f);
    v.modal_phases.fill(0.0f);
    v.metal_phases.fill(0.0f);
    v.sub_phase = 0.0f;
    v.mod_phase = 0.0f;
    v.vib_phase = 0.0f;
    v.over_phase = 0.0f;
    v.svf_l.reset();
    v.svf_r.reset();
    v.ng.rng = ps->rng_seed;
    ps->rng_seed = ps->rng_seed * 1664525u + 1013904223u;
    float fs = static_cast<float>(ps->sr);

    if (v.patch.mode == 1) {
        float vel_br = std::clamp(v.patch.key_brightness * (0.55f + 0.65f * vel), 0.08f, 1.0f);
        v.key_ham_bp.reset();
        v.key_ham_bp.configure(2, fs, std::clamp(800.0f + vel_br * 3200.0f, 300.0f, 7000.0f), 1.3f);
        v.key_warm_l.reset();
        v.key_warm_r.reset();
        v.key_warm_l.configure(5, fs, 260.0f, 0.707f, v.patch.key_warmth * 5.0f);
        v.key_warm_r.configure(5, fs, 260.0f, 0.707f, v.patch.key_warmth * 5.0f);
    } else if (v.patch.mode == 2) {
        FormantDef fd = vowel_formants(v.patch.voice_vowel);
        for (int i = 0; i < 4; ++i) {
            auto ui = static_cast<std::size_t>(i);
            v.formants_l[ui].reset();
            v.formants_r[ui].reset();
            v.formants_l[ui].configure(2, fs, fd.freq[ui] * v.patch.voice_formant_shift, fd.q[ui]);
            v.formants_r[ui].configure(2, fs, fd.freq[ui] * v.patch.voice_formant_shift, fd.q[ui]);
        }
        for (int u = 0; u < v.patch.voice_unison; ++u) {
            v.phases[static_cast<std::size_t>(u)] = static_cast<float>(u) * 0.21f;
        }
    } else if (v.patch.mode == 3) {
        v.ks_l.trigger(
            fs, freq * 0.999f, vel,
            v.patch.pluck_pick, v.patch.pluck_damping, v.patch.pluck_bright,
            v.patch.pluck_body_res, v.patch.pluck_body_hz, v.ng.rng
        );
        v.ks_r.trigger(
            fs, freq * 1.001f, vel,
            std::clamp(v.patch.pluck_pick + 0.02f, 0.05f, 0.5f),
            v.patch.pluck_damping, v.patch.pluck_bright,
            v.patch.pluck_body_res, v.patch.pluck_body_hz * 1.06f, v.ng.rng ^ 0x9E37u
        );
    } else if (v.patch.mode == 4) {
        v.drum_lp.reset();
        v.drum_wire_bp.reset();
        v.drum_metal_hp.reset();
        v.drum_click_hp.reset();
        v.drum_lp.configure(0, fs, 160.0f + v.patch.drum_tone * 4600.0f, 0.707f);
        v.drum_wire_bp.configure(2, fs, v.patch.drum_wire_hz, 1.15f);
        v.drum_metal_hp.configure(1, fs, 4800.0f + v.patch.drum_tone * 3200.0f, 0.85f);
        v.drum_click_hp.configure(1, fs, 1600.0f + v.patch.drum_tone * 2800.0f, 0.9f);
    }
}

void cfire_audio_polysynth_note_off(cfire_audio_polysynth_t ps, int32_t voice_id) {
    if (!ps) return;
    std::lock_guard<std::mutex> lock(ps->mtx);
    for (auto& v : ps->voices) {
        if (v.active && v.id == voice_id && !v.releasing) {
            if (ps->sustain_pedal && v.patch.mode != 4) {
                v.sustained = true;
            } else {
                v.releasing = true;
                v.rel_t = 0.0f;
                v.rel_level = std::max(0.001f, v.last_env);
            }
        }
    }
}

void cfire_audio_polysynth_all_notes_off(cfire_audio_polysynth_t ps) {
    if (!ps) return;
    std::lock_guard<std::mutex> lock(ps->mtx);
    for (auto& v : ps->voices) {
        if (v.active && !v.releasing) {
            v.sustained = false;
            v.releasing = true;
            v.rel_t = 0.0f;
            v.rel_level = std::max(0.001f, v.last_env);
        }
    }
}

int32_t cfire_audio_polysynth_active_voices(cfire_audio_polysynth_t ps) {
    if (!ps) return 0;
    std::lock_guard<std::mutex> lock(ps->mtx);
    int32_t count = 0;
    for (const auto& v : ps->voices) {
        if (v.active) ++count;
    }
    return count;
}

void cfire_audio_polysynth_render_block_out(cfire_audio_polysynth_t ps, int32_t frames, cfire_owned_bytes* out_pcm) {
    if (!out_pcm) return;
    *out_pcm = cfire_owned_bytes{nullptr, 0, 0};
    if (!ps || frames <= 0) return;

    std::lock_guard<std::mutex> lock(ps->mtx);
    std::int32_t n_frames = std::clamp<int32_t>(frames, 1, 16384);
    float fs = static_cast<float>(ps->sr);
    float dt_sec = 1.0f / fs;
    float bend_mul = cfire::pmath::pow(2.0f, ps->pitch_bend_semis / 12.0f);
    std::vector<float> out(static_cast<std::size_t>(n_frames * 2), 0.0f);
    constexpr std::array<float, 6> kMetalRatios = {1.0f, 1.342f, 1.231f, 1.653f, 1.952f, 2.152f};

    for (std::int32_t f = 0; f < n_frames; ++f) {
        float dry_l = 0.0f;
        float dry_r = 0.0f;
        float send_l = 0.0f;
        float send_r = 0.0f;

        for (auto& v : ps->voices) {
            if (!v.active) continue;
            const auto& p = v.patch;
            float env = 0.0f;
            float vl = 0.0f, vr = 0.0f;
            float eff_hz = std::clamp(v.hz * bend_mul, 20.0f, fs * 0.42f);

            if (p.mode == 0) { // Analog / FM Synth
                float sat_k = 1.0f + p.drive * 3.0f;
                env = adsr_eval(v.env_t, p.attack_sec, p.decay_sec, p.sustain, p.release_sec, v.releasing, v.rel_level, v.rel_t);
                if (v.releasing && v.rel_t >= p.release_sec) {
                    v.active = false;
                    continue;
                }
                float mod = 0.0f;
                if (p.fm_index > 0.001f) {
                    float fm_e = cfire::pmath::exp(-v.env_t * (4.0f / std::max(0.05f, p.decay_sec)));
                    mod = cfire::pmath::sin(v.mod_phase * kTwoPi) * p.fm_index * fm_e * (1.0f / kTwoPi);
                    v.mod_phase += (eff_hz * p.fm_ratio) / fs;
                    if (v.mod_phase >= 1.0f) v.mod_phase -= 1.0f;
                }
                std::int32_t uni = p.unison;
                float inv_u = 1.0f / std::sqrt(static_cast<float>(uni));
                for (int u = 0; u < uni; ++u) {
                    auto uu = static_cast<std::size_t>(u);
                    float off = (uni == 1) ? 0.0f : (static_cast<float>(u) / static_cast<float>(uni - 1) - 0.5f) * 2.0f;
                    float dt = (eff_hz * cfire::pmath::pow(2.0f, (off * p.detune_cents) / 1200.0f)) / fs;
                    float osc = v.ng.sample_osc(p.wave_kind, v.phases[uu] + mod, dt);
                    float ang = (off * 0.65f + 1.0f) * (kPi * 0.25f);
                    vl += osc * cfire::pmath::cos(ang);
                    vr += osc * cfire::pmath::sin(ang);
                    v.phases[uu] += dt;
                    if (v.phases[uu] >= 1.0f) v.phases[uu] -= 1.0f;
                }
                vl *= inv_u * 0.45f;
                vr *= inv_u * 0.45f;
                if (p.sub_level > 0.001f) {
                    float sub = cfire::pmath::sin(v.sub_phase * kTwoPi) * p.sub_level * 0.3f;
                    vl += sub;
                    vr += sub;
                    v.sub_phase += (eff_hz * 0.5f) / fs;
                    if (v.sub_phase >= 1.0f) v.sub_phase -= 1.0f;
                }
                float fc = p.cutoff_hz + p.filter_env_hz * env;
                vl = v.svf_l.process_lp(vl, fs, fc, p.resonance) * env * v.vel;
                vr = v.svf_r.process_lp(vr, fs, fc, p.resonance) * env * v.vel;
                if (p.drive > 0.01f) {
                    vl = soft_clip_tanh(vl, sat_k);
                    vr = soft_clip_tanh(vr, sat_k);
                }
            } else if (p.mode == 1) { // Modal Key / Piano / Organ (full material parity)
                float rel_env = 1.0f;
                if (v.releasing) {
                    if (v.rel_t >= p.key_release) {
                        v.active = false;
                        continue;
                    }
                    rel_env = cfire::pmath::exp(-v.rel_t * (5.5f / std::max(0.01f, p.key_release)));
                }
                float atk = (v.env_t < 0.0025f) ? (v.env_t / 0.0025f) : 1.0f;
                float B = p.key_inharm * p.key_inharm * 0.0028f;
                float vel_br = std::clamp(p.key_brightness * (0.55f + 0.65f * v.vel), 0.08f, 1.0f);
                float det_mul = cfire::pmath::pow(2.0f, p.key_detune / 1200.0f);
                float dec = std::max(0.08f, p.key_decay);
                float sum_l = 0.0f, sum_r = 0.0f;
                int mat = p.key_material;
                int max_p = (mat == 2) ? 4 : ((mat == 3) ? 5 : ((mat == 1) ? 6 : ((mat == 4 || mat == 5) ? 8 : ((mat == 6) ? 9 : 10))));
                for (int i = 0; i < max_p; ++i) {
                    auto ui = static_cast<std::size_t>(i);
                    float n = static_cast<float>(i + 1);
                    float ratio = n;
                    float amp = 0.0f;
                    float rate = 1.0f;
                    if (mat == 2) {
                        constexpr std::array<float, 4> m_rat = {1.0f, 3.98f, 9.2f, 15.1f};
                        constexpr std::array<float, 4> m_amp = {1.0f, 0.26f, 0.08f, 0.03f};
                        ratio = m_rat[ui]; amp = m_amp[ui] * (i == 0 ? 1.0f : vel_br); rate = (2.6f + n * 2.2f) / dec;
                    } else if (mat == 3) {
                        constexpr std::array<float, 5> k_rat = {1.0f, 5.95f, 11.9f, 2.0f, 3.0f};
                        constexpr std::array<float, 5> k_amp = {1.0f, 0.28f, 0.09f, 0.20f, 0.08f};
                        ratio = k_rat[ui]; amp = k_amp[ui] * (i == 0 ? 1.0f : vel_br); rate = (2.2f + n * 1.4f) / dec;
                    } else if (mat == 4 || mat == 5) {
                        constexpr std::array<float, 8> b_rat = {1.0f, 2.0f, 2.756f, 4.07f, 5.404f, 6.18f, 8.21f, 9.7f};
                        ratio = b_rat[ui] * (1.0f + p.key_inharm * 0.02f * n);
                        amp = cfire::pmath::pow(0.68f, n - 1.0f) * (i == 0 ? 1.0f : (0.5f + 0.7f * vel_br));
                        rate = (1.6f + n * (mat == 4 ? 0.55f : 0.85f)) / dec;
                    } else if (mat == 6) {
                        constexpr std::array<float, 9> o_rat = {0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 8.0f};
                        constexpr std::array<float, 9> o_amp = {0.55f, 1.0f, 0.45f, 0.72f, 0.36f, 0.52f, 0.22f, 0.28f, 0.20f};
                        ratio = o_rat[ui]; amp = o_amp[ui] * (i <= 1 ? 1.0f : vel_br); rate = 0.04f;
                    } else if (mat == 1) {
                        ratio = n * std::sqrt(1.0f + B * 0.5f * n * n);
                        amp = cfire::pmath::pow(0.45f, n - 1.0f) * (i == 0 ? 1.0f : vel_br * 0.7f);
                        rate = (1.8f + n * 1.15f) / dec;
                    } else {
                        ratio = n * std::sqrt(1.0f + B * n * n);
                        amp = cfire::pmath::pow(0.56f + vel_br * 0.24f, n - 1.0f) * (1.0f / cfire::pmath::pow(n, 0.45f));
                        rate = (1.7f + n * (0.9f + (1.0f - vel_br) * 0.8f)) / dec;
                    }
                    float pf = eff_hz * ratio;
                    if (pf >= fs * 0.44f) continue;
                    float pe = cfire::pmath::exp(-v.env_t * rate);
                    sum_l += cfire::pmath::sin(v.modal_phases[ui] * kTwoPi) * amp * pe;
                    sum_r += cfire::pmath::sin(v.modal_phases[ui + 10] * kTwoPi) * amp * pe;
                    v.modal_phases[ui] += (pf / std::sqrt(det_mul)) / fs;
                    v.modal_phases[ui + 10] += (pf * std::sqrt(det_mul)) / fs;
                    if (v.modal_phases[ui] >= 1.0f) v.modal_phases[ui] -= 1.0f;
                    if (v.modal_phases[ui + 10] >= 1.0f) v.modal_phases[ui + 10] -= 1.0f;
                }
                if (p.key_tine_fm > 0.001f) {
                    float fm_ratio = (mat == 1) ? 7.0f : (mat == 4 ? 3.5f : 2.0f);
                    float fe = cfire::pmath::exp(-v.env_t * (6.5f / dec));
                    float tine = cfire::pmath::sin(v.sub_phase * kTwoPi + cfire::pmath::sin(v.mod_phase * kTwoPi) * p.key_tine_fm * 3.2f * vel_br * fe) * p.key_tine_fm * 0.4f * fe;
                    sum_l += tine;
                    sum_r += tine;
                    v.sub_phase += eff_hz / fs;
                    v.mod_phase += (eff_hz * fm_ratio) / fs;
                    if (v.sub_phase >= 1.0f) v.sub_phase -= 1.0f;
                    if (v.mod_phase >= 1.0f) v.mod_phase -= 1.0f;
                }
                float h_sig = 0.0f;
                if (p.key_hammer > 0.001f && v.env_t < 0.035f) {
                    float h_env = cfire::pmath::exp(-v.env_t / 0.0045f);
                    h_sig = v.key_ham_bp.process(v.ng.pink()) * p.key_hammer * h_env * 1.1f;
                }
                float mid = 0.5f * (sum_l + sum_r) + h_sig;
                float side = 0.5f * (sum_l - sum_r) * (0.4f + p.key_width * 1.4f);
                if (mat == 1) {
                    side += mid * cfire::pmath::sin(v.vib_phase * kTwoPi) * 0.14f;
                    v.vib_phase += 4.2f / fs;
                    if (v.vib_phase >= 1.0f) v.vib_phase -= 1.0f;
                }
                float scale = 0.30f * v.vel * atk * rel_env;
                vl = v.key_warm_l.process((mid + side) * scale);
                vr = v.key_warm_r.process((mid - side) * scale);
                if (p.key_warmth > 0.01f) {
                    float sat_k = 1.0f + p.key_warmth * 1.2f;
                    vl = soft_clip_tanh(vl, sat_k);
                    vr = soft_clip_tanh(vr, sat_k);
                }
                float fund_rate = (mat == 6) ? 0.04f : (1.7f / dec);
                env = atk * rel_env * cfire::pmath::exp(-v.env_t * fund_rate);
                if (mat != 6 && v.env_t > 0.08f && env < 0.0004f) {
                    v.active = false;
                    continue;
                }
            } else if (p.mode == 2) { // Stereo Unison Formant Voice
                env = adsr_eval(v.env_t, p.voice_attack, 0.05f, 1.0f, p.voice_release, v.releasing, v.rel_level, v.rel_t);
                if (v.releasing && v.rel_t >= p.voice_release) {
                    v.active = false;
                    continue;
                }
                float vib = cfire::pmath::pow(2.0f, (cfire::pmath::sin(v.vib_phase * kTwoPi) * p.voice_vib_cents * std::clamp(v.env_t / 0.14f, 0.0f, 1.0f)) / 1200.0f);
                v.vib_phase += p.voice_vib_hz / fs;
                if (v.vib_phase >= 1.0f) v.vib_phase -= 1.0f;
                std::int32_t uni = p.voice_unison;
                float inv_u = 1.0f / std::sqrt(static_cast<float>(uni));
                float src_l = 0.0f, src_r = 0.0f;
                for (int u = 0; u < uni; ++u) {
                    auto uu = static_cast<std::size_t>(u);
                    float off = (uni == 1) ? 0.0f : (static_cast<float>(u) / static_cast<float>(uni - 1) - 0.5f) * 2.0f;
                    float det = cfire::pmath::pow(2.0f, (off * 11.0f) / 1200.0f);
                    float dt = (eff_hz * det * vib) / fs;
                    float glot = v.ng.sample_osc(2, v.phases[uu], dt) * 0.65f + cfire::pmath::sin(v.phases[uu] * kTwoPi) * 0.35f;
                    float ang = (off * 0.65f + 1.0f) * (kPi * 0.25f);
                    src_l += glot * cfire::pmath::cos(ang) * 1.41421356f;
                    src_r += glot * cfire::pmath::sin(ang) * 1.41421356f;
                    v.phases[uu] += dt;
                    if (v.phases[uu] >= 1.0f) v.phases[uu] -= 1.0f;
                }
                src_l *= inv_u;
                src_r *= inv_u;
                float air = v.ng.pink() * p.voice_breath * 0.9f;
                src_l = src_l * (1.0f - p.voice_breath * 0.45f) + air;
                src_r = src_r * (1.0f - p.voice_breath * 0.45f) + air;
                FormantDef fd = vowel_formants(p.voice_vowel);
                float fl = 0.0f, fr = 0.0f;
                for (int i = 0; i < 4; ++i) {
                    auto ui = static_cast<std::size_t>(i);
                    fl += v.formants_l[ui].process(src_l) * fd.amp[ui];
                    fr += v.formants_r[ui].process(src_r) * fd.amp[ui];
                }
                vl = fl * 0.7f * v.vel * env;
                vr = fr * 0.7f * v.vel * env;
            } else if (p.mode == 3) { // Stereo Karplus-Strong Pluck
                float sl = v.ks_l.step(p.pluck_decay, fs, eff_hz);
                float sr_v = v.ks_r.step(p.pluck_decay, fs, eff_hz);
                float rel_env = 1.0f;
                if (v.releasing) {
                    if (v.rel_t >= 0.08f) {
                        v.active = false;
                        continue;
                    }
                    rel_env = 1.0f - v.rel_t / 0.08f;
                }
                env = rel_env * cfire::pmath::exp(-v.env_t * (5.5f / std::max(0.05f, p.pluck_decay)));
                if (v.env_t > p.pluck_decay) {
                    v.active = false;
                    continue;
                }
                float mid = 0.5f * (sl + sr_v);
                float side = 0.5f * (sl - sr_v) * p.pluck_width;
                vl = (mid + side) * 0.65f * rel_env;
                vr = (mid - side) * 0.65f * rel_env;
            } else { // mode == 4: Real-time Drum voice
                float dec = p.drum_decay_sec;
                if (v.env_t >= dec * 1.25f) {
                    v.active = false;
                    continue;
                }
                float t = v.env_t;
                float tau_pitch = std::max(0.002f, p.drum_sweep_ms * 0.001f);
                float body_env = cfire::pmath::exp(-t * (5.2f / dec));
                float cur_hz = p.drum_pitch_hz * (1.0f + (p.drum_pitch_drop - 1.0f) * cfire::pmath::exp(-t / tau_pitch));
                float body = cfire::pmath::sin(v.phases[0] * kTwoPi);
                if (p.drum_kind == 4 || p.drum_kind == 7 || p.drum_kind == 6 || p.drum_kind == 9) {
                    float over_ratio = (p.drum_kind == 7) ? 2.756f : (p.drum_kind == 6 ? 1.59f : 1.52f);
                    body = body * 0.78f + cfire::pmath::sin(v.over_phase * kTwoPi) * 0.28f * cfire::pmath::exp(-t * (9.5f / dec));
                    v.over_phase += (cur_hz * over_ratio) / fs;
                }
                body = v.drum_lp.process(body * body_env);
                v.phases[0] += cur_hz / fs;
                if (v.phases[0] >= 1.0f) v.phases[0] -= 1.0f;

                float click_sig = v.drum_click_hp.process(v.ng.white()) * cfire::pmath::exp(-t / 0.0045f) * p.drum_click * 0.65f;
                float noise_sig = 0.0f;
                if (p.drum_kind == 3) {
                    float c_env = 0.0f;
                    for (int tap = 0; tap < 4; ++tap) {
                        float dt = t - static_cast<float>(tap) * 0.011f;
                        if (dt >= 0.0f) {
                            float tap_dec = (tap == 3) ? (dec * 0.65f) : 0.014f;
                            c_env += cfire::pmath::exp(-dt / std::max(0.004f, tap_dec)) * (tap == 3 ? 0.9f : 0.55f);
                        }
                    }
                    noise_sig = v.drum_wire_bp.process(v.ng.white()) * c_env * (0.45f + p.drum_snare_wire * 0.65f);
                } else if (p.drum_snare_wire > 0.001f || p.drum_kind == 1 || p.drum_kind == 8) {
                    float w_env = (p.drum_kind == 8)
                        ? cfire::pmath::sin(std::clamp(t / std::max(0.01f, dec * 0.3f), 0.0f, 1.0f) * kPi * 0.5f) * cfire::pmath::exp(-t * (6.0f / dec))
                        : cfire::pmath::exp(-t * (6.5f / dec));
                    float wn = (p.drum_kind == 8) ? v.ng.pink() : v.ng.white();
                    noise_sig = v.drum_wire_bp.process(wn) * w_env * std::max(p.drum_snare_wire, p.drum_kind == 8 ? 0.7f : 0.0f);
                }
                float metal_sig = 0.0f;
                if (p.drum_metal > 0.001f) {
                    float m_sum = 0.0f;
                    float m_base = std::max(240.0f, p.drum_pitch_hz * 0.55f);
                    for (int i = 0; i < 6; ++i) {
                        auto ui = static_cast<std::size_t>(i);
                        float mp = v.metal_phases[ui];
                        m_sum += (mp < 0.5f ? 1.0f : -1.0f);
                        v.metal_phases[ui] = mp + (m_base * kMetalRatios[ui]) / fs;
                        if (v.metal_phases[ui] >= 1.0f) v.metal_phases[ui] -= 1.0f;
                    }
                    metal_sig = v.drum_metal_hp.process(m_sum * 0.16f + v.ng.white() * 0.35f) * cfire::pmath::exp(-t * (6.2f / dec)) * p.drum_metal;
                }
                float mix = (body * (1.0f - p.drum_metal * 0.75f) + click_sig + noise_sig + metal_sig) * v.vel;
                if (p.drum_drive > 0.001f) mix = soft_clip_tanh(mix, 1.0f + p.drum_drive * 3.8f);
                env = body_env;
                vl = mix * 0.85f;
                vr = vl;
            }

            v.last_env = env;
            v.env_t += dt_sec;
            if (v.releasing) v.rel_t += dt_sec;
            if (!ps->master_reverb_override) {
                float s = std::clamp(p.reverb_send, 0.0f, 1.0f);
                float dg = cfire::pmath::cos(s * (kPi * 0.5f));
                float wg = cfire::pmath::sin(s * (kPi * 0.5f));
                dry_l += vl * dg;
                dry_r += vr * dg;
                send_l += vl * wg;
                send_r += vr * wg;
            } else {
                dry_l += vl;
                dry_r += vr;
            }
        }

        float ol = dry_l, or_ = dry_r;
        if (!ps->master_reverb_override) {
            float rev_l = 0.0f, rev_r = 0.0f;
            ps->reverb.process_frame(send_l, send_r, rev_l, rev_r);
            ol = (dry_l + rev_l) * ps->master_volume;
            or_ = (dry_r + rev_r) * ps->master_volume;
        } else {
            if (ps->master_reverb_wet > 0.001f) {
                ps->reverb.process_frame(dry_l, dry_r, ol, or_);
            }
            ol *= ps->master_volume;
            or_ *= ps->master_volume;
        }
        out[static_cast<std::size_t>(f * 2)] = soft_limit_sample(ol, 0.96f);
        out[static_cast<std::size_t>(f * 2 + 1)] = soft_limit_sample(or_, 0.96f);
    }

    *out_pcm = pack_f32_bytes(out);
}

} // extern "C"
