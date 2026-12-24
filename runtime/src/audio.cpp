// runtime/src/audio.cpp — ext:audio C-ABI Implementation (libcfire_audio.a)

#include "../abi/cfire_audio_abi.h"
#include "../detail/cfire_portable_math.hpp"
#pragma STDC FP_CONTRACT OFF
#include "../abi/cfire_abi_cpp.hpp"
#include "../cfire_web_host.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <format>
#include <memory>
#include <mutex>
#include <span>
#include <string_view>
#include <thread>
#include <vector>

#if defined(__APPLE__)
#include <AudioToolbox/AudioToolbox.h>
#include <TargetConditionals.h>
#if CFIRE_TARGET_IOS
#include <objc/message.h>
#include <objc/runtime.h>
#endif
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX 1
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN 1
#endif
#include <windows.h>
#include <mmsystem.h>
#elif defined(__linux__)
#include <dlfcn.h>
#include <pthread.h>
#include <time.h>
#endif

#if CFIRE_TARGET_IOS && defined(CFIRE_IOS_AUDIO_SWIFT)
extern "C" {
    typedef void (*cfire_ios_audio_pull_cb_t)(float* out_l, float* out_r, std::int32_t frames);
    std::int32_t cfire_ios_audio_start(std::int32_t sample_rate, cfire_ios_audio_pull_cb_t pull_cb);
    void cfire_ios_audio_stop(void);
    void cfire_ios_audio_ensure_running(void);
    void cfire_ios_audio_set_session_mode(std::int32_t mode);
    void cfire_ios_audio_pause(void);
    void cfire_ios_audio_resume(void);
}
#endif

struct cfire_audio_sound_s {
    std::atomic<std::size_t> refs{1};
    std::vector<float> samples{};
    std::int32_t sample_rate = 48000;
    std::int32_t channels = 2;
    std::atomic<float> volume{1.0f};
    std::atomic<float> pitch{1.0f};
    std::atomic<float> pan{0.0f};
    std::atomic<bool> looping{false};
};

struct cfire_audio_stream_s {
    std::atomic<std::size_t> refs{1};
    std::mutex mtx{};
    std::vector<float> ring{};
    std::size_t read_pos = 0;
    std::size_t write_pos = 0;
    std::size_t count = 0;
    std::int32_t sample_rate = 48000;
    std::int32_t channels = 2;
    std::atomic<float> volume{1.0f};
    std::atomic<bool> playing{true};
    std::atomic<bool> closed{false};
    std::atomic<float> rms{0.0f};
    std::atomic<float> peak{0.0f};

    explicit cfire_audio_stream_s(std::int32_t sr, std::int32_t ch, std::size_t cap_frames = 32768)
        : ring(cap_frames * static_cast<std::size_t>(std::max<std::int32_t>(1, ch)), 0.0f),
          sample_rate(std::max<std::int32_t>(8000, sr)),
          channels(std::clamp<std::int32_t>(ch, 1, 2)) {}

    void push_interleaved(std::span<const float> src) noexcept {
        if (src.empty() || closed.load(std::memory_order_relaxed)) return;
        float sum_sq = 0.0f;
        float pk = 0.0f;
        for (float v : src) {
            float av = std::abs(v);
            sum_sq += v * v;
            if (av > pk) pk = av;
        }
        float cur_rms = std::sqrt(sum_sq / static_cast<float>(src.size()));
        rms.store(std::clamp(cur_rms, 0.0f, 1.0f), std::memory_order_relaxed);
        peak.store(std::clamp(pk, 0.0f, 1.0f), std::memory_order_relaxed);

        std::lock_guard<std::mutex> lock(mtx);
        std::size_t cap = ring.size();
        if (cap == 0) return;
        for (float s : src) {
            ring[write_pos] = std::clamp(s, -1.0f, 1.0f);
            write_pos = (write_pos + 1) % cap;
            if (count < cap) {
                ++count;
            } else {
                read_pos = (read_pos + 1) % cap;
            }
        }
    }

    auto pop_stereo_add(float* out_stereo, std::int32_t frames, std::int32_t device_sr) noexcept -> std::int32_t {
        if (!playing.load(std::memory_order_relaxed) || closed.load(std::memory_order_relaxed)) return 0;
        std::lock_guard<std::mutex> lock(mtx);
        if (count == 0) {
            rms.store(rms.load(std::memory_order_relaxed) * 0.85f, std::memory_order_relaxed);
            peak.store(peak.load(std::memory_order_relaxed) * 0.85f, std::memory_order_relaxed);
            return 0;
        }
        float vol = volume.load(std::memory_order_relaxed);
        std::size_t cap = ring.size();
        std::size_t ch = static_cast<std::size_t>(channels);
        (void)device_sr;
        std::int32_t mixed = 0;
        for (std::int32_t f = 0; f < frames; ++f) {
            if (count < ch) break;
            float l = ring[read_pos];
            read_pos = (read_pos + 1) % cap;
            float r = (ch == 2) ? ring[read_pos] : l;
            if (ch == 2) read_pos = (read_pos + 1) % cap;
            count -= ch;
            out_stereo[f * 2] += l * vol;
            out_stereo[f * 2 + 1] += r * vol;
            ++mixed;
        }
        return mixed;
    }

    auto queued_frames() noexcept -> std::int32_t {
        std::lock_guard<std::mutex> lock(mtx);
        return static_cast<std::int32_t>(count / static_cast<std::size_t>(std::max<std::int32_t>(1, channels)));
    }

    void clear() noexcept {
        std::lock_guard<std::mutex> lock(mtx);
        read_pos = 0;
        write_pos = 0;
        count = 0;
        rms.store(0.0f, std::memory_order_relaxed);
        peak.store(0.0f, std::memory_order_relaxed);
    }
};

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

struct OscNoiseState {
    std::uint32_t rng = 0x12345678u;
    float b0 = 0.0f;
    float b1 = 0.0f;
    float b2 = 0.0f;
    float b3 = 0.0f;
    float b4 = 0.0f;
    float b5 = 0.0f;
    float b6 = 0.0f;
    float brown = 0.0f;
    float tri_int = 0.0f;
};

inline auto next_white_noise(std::uint32_t& rng_state) noexcept -> float {
    rng_state = rng_state * 1664525u + 1013904223u;
    float norm = static_cast<float>(rng_state & 0x00FFFFFFu) / static_cast<float>(0x00800000u);
    return norm - 1.0f;
}

inline auto polyblep_residual(float t, float dt) noexcept -> float {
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

auto sample_oscillator_blep(int32_t kind, float phase, float phase_inc, OscNoiseState& st) noexcept -> float {
    float p = phase - cfire::pmath::floor(phase);
    float dt = std::clamp(phase_inc, 0.0f, 0.49f);
    switch (kind) {
        case 0: return cfire::pmath::sin(p * kTwoPi);
        case 1: { // PolyBLEP anti-aliased Square
            float val = p < 0.5f ? 1.0f : -1.0f;
            val += polyblep_residual(p, dt);
            float p2 = p + 0.5f;
            if (p2 >= 1.0f) p2 -= 1.0f;
            val -= polyblep_residual(p2, dt);
            return std::clamp(val, -1.2f, 1.2f);
        }
        case 2: { // PolyBLEP anti-aliased Saw
            float val = 2.0f * p - 1.0f;
            val -= polyblep_residual(p, dt);
            return std::clamp(val, -1.2f, 1.2f);
        }
        case 3: { // Leaky-integrated PolyBLEP Triangle (falls back smoothly to naive at very low dt)
            if (dt > 1e-5f) {
                float sq = p < 0.5f ? 1.0f : -1.0f;
                sq += polyblep_residual(p, dt);
                float p2 = p + 0.5f;
                if (p2 >= 1.0f) p2 -= 1.0f;
                sq -= polyblep_residual(p2, dt);
                st.tri_int = dt * sq + (1.0f - dt * 0.5f) * st.tri_int;
                return std::clamp(st.tri_int * 4.0f, -1.0f, 1.0f);
            }
            return 1.0f - 4.0f * std::abs(p - 0.5f);
        }
        case 4: { // White noise
            return next_white_noise(st.rng);
        }
        case 5: { // Pink noise (Paul Kellet 6-pole approximation, -3 dB/oct)
            float w = next_white_noise(st.rng);
            st.b0 = 0.99886f * st.b0 + w * 0.0555179f;
            st.b1 = 0.99332f * st.b1 + w * 0.0750759f;
            st.b2 = 0.96900f * st.b2 + w * 0.1538520f;
            st.b3 = 0.86650f * st.b3 + w * 0.3104856f;
            st.b4 = 0.55000f * st.b4 + w * 0.5329522f;
            st.b5 = -0.7616f * st.b5 - w * 0.0168980f;
            float pink = st.b0 + st.b1 + st.b2 + st.b3 + st.b4 + st.b5 + st.b6 + w * 0.5362f;
            st.b6 = w * 0.115926f;
            if (std::abs(st.b0) < 1e-20f) st.b0 = 0.0f;
            if (std::abs(st.b1) < 1e-20f) st.b1 = 0.0f;
            if (std::abs(st.b2) < 1e-20f) st.b2 = 0.0f;
            if (std::abs(st.b3) < 1e-20f) st.b3 = 0.0f;
            if (std::abs(st.b4) < 1e-20f) st.b4 = 0.0f;
            if (std::abs(st.b5) < 1e-20f) st.b5 = 0.0f;
            return std::clamp(pink * 0.18f, -1.0f, 1.0f);
        }
        case 6: { // Brown noise (leaky integrator, -6 dB/oct)
            float w = next_white_noise(st.rng);
            st.brown = (st.brown + 0.04f * w) * 0.992f;
            if (std::abs(st.brown) < 1e-20f) st.brown = 0.0f;
            return std::clamp(st.brown * 3.0f, -1.0f, 1.0f);
        }
        default: break;
    }
    return 0.0f;
}

struct ActiveVoice {
    cfire_audio_sound_s* data{nullptr}; // retained while registered
    double cursor_frame = 0.0;
    bool paused = false;
    bool active = false;
    bool use_overrides = false;
    float gain_override = 1.0f;
    float pitch_override = 1.0f;
    float pan_override = 0.0f;
};

std::atomic<std::uint32_t> g_play_jitter_seq{0x9E3779B9u};

#if CFIRE_TARGET_IOS
inline void activate_ios_audio_session(int32_t mode = 1) noexcept {
    Class session_cls = objc_getClass("AVAudioSession");
    if (!session_cls) return;
    SEL shared_sel = sel_registerName("sharedInstance");
    using SharedFn = id (*)(Class, SEL);
    id session = reinterpret_cast<SharedFn>(objc_msgSend)(session_cls, shared_sel);
    if (!session) return;

    Class nsstr_cls = objc_getClass("NSString");
    if (!nsstr_cls) return;
    SEL utf8_sel = sel_registerName("stringWithUTF8String:");
    using StrFn = id (*)(Class, SEL, const char*);
    const char* cat_name = "AVAudioSessionCategoryPlayback";
    std::uint64_t opts = 1ULL;
    if (mode == 0) {
        cat_name = "AVAudioSessionCategoryAmbient";
        opts = 1ULL;
    } else if (mode == 2) {
        cat_name = "AVAudioSessionCategorySoloAmbient";
        opts = 0ULL;
    }
    id category = reinterpret_cast<StrFn>(objc_msgSend)(nsstr_cls, utf8_sel, cat_name);

    SEL set_cat_opts_sel = sel_registerName("setCategory:withOptions:error:");
    if (class_respondsToSelector(object_getClass(session), set_cat_opts_sel)) {
        using SetCatOptsFn = bool (*)(id, SEL, id, std::uint64_t, id*);
        id err = nullptr;
        (void)reinterpret_cast<SetCatOptsFn>(objc_msgSend)(session, set_cat_opts_sel, category, opts, &err);
    } else {
        SEL set_cat_sel = sel_registerName("setCategory:error:");
        if (class_respondsToSelector(object_getClass(session), set_cat_sel)) {
            using SetCatFn = bool (*)(id, SEL, id, id*);
            id err = nullptr;
            (void)reinterpret_cast<SetCatFn>(objc_msgSend)(session, set_cat_sel, category, &err);
        }
    }
    SEL set_act_sel = sel_registerName("setActive:error:");
    if (class_respondsToSelector(object_getClass(session), set_act_sel)) {
        using SetActFn = bool (*)(id, SEL, bool, id*);
        id err = nullptr;
        (void)reinterpret_cast<SetActFn>(objc_msgSend)(session, set_act_sel, true, &err);
    }
}
#endif

struct Engine {
    std::mutex mtx{};
    std::atomic<bool> ready{false};
    std::atomic<bool> headless{false};
    std::int32_t sample_rate = 48000;
    std::int32_t channels = 2;
    std::atomic<std::int32_t> session_mode{1};
    std::atomic<std::int64_t> idle_suspend_ms{0};
    std::atomic<std::int64_t> idle_frames{0};
    std::atomic<bool> suspended_for_idle{false};
    std::atomic<float> master_vol{1.0f};
    std::atomic<float> master_rms{0.0f};
    std::atomic<float> master_peak{0.0f};
    std::vector<ActiveVoice> voices{};
    std::vector<cfire_audio_stream_s*> streams{}; // retained while registered

#if defined(__APPLE__)
    AudioQueueRef queue = nullptr;
    static constexpr int kNumBuffers = 3;
    static constexpr int kBufferFrames = 1024;
    AudioQueueBufferRef buffers[kNumBuffers]{};
#elif defined(_WIN32)
    static constexpr int kWinNumBuffers = 3;
    static constexpr int kWinBufferFrames = 1024;
    HWAVEOUT h_wave_out = nullptr;
    WAVEHDR win_hdrs[kWinNumBuffers]{};
    std::vector<std::int16_t> win_pcm[kWinNumBuffers]{};
    bool win_prepared[kWinNumBuffers]{};
    bool win_submitted[kWinNumBuffers]{};
    std::thread win_thread{};
    std::atomic<bool> win_thread_running{false};
#elif defined(__linux__)
    void* asound_handle = nullptr;
    void* pcm_handle = nullptr;
    pthread_t audio_thread{};
    std::atomic<bool> thread_running{false};
#endif

    void mix_frames(float* out_stereo, std::int32_t frames) noexcept {
        std::memset(out_stereo, 0, static_cast<std::size_t>(frames * 2) * sizeof(float));
        float mvol = master_vol.load(std::memory_order_relaxed);
        bool any_active = false;
        {
            std::lock_guard<std::mutex> lock(mtx);
            for (auto& v : voices) {
                if (!v.active || v.paused || !v.data) continue;
                any_active = true;
                const auto& sd = *v.data;
                std::int32_t total_frames = (sd.channels > 0)
                    ? static_cast<std::int32_t>(sd.samples.size() / static_cast<std::size_t>(sd.channels))
                    : 0;
                if (total_frames <= 0) {
                    v.active = false;
                    continue;
                }
                float svol = sd.volume.load(std::memory_order_relaxed);
                float spitch = std::clamp(sd.pitch.load(std::memory_order_relaxed), 0.125f, 4.0f);
                float span = std::clamp(sd.pan.load(std::memory_order_relaxed), -1.0f, 1.0f);
                if (v.use_overrides) {
                    svol = std::clamp(svol * v.gain_override, 0.0f, 4.0f);
                    spitch = std::clamp(v.pitch_override, 0.125f, 4.0f);
                    span = std::clamp(v.pan_override, -1.0f, 1.0f);
                }
                bool loop = sd.looping.load(std::memory_order_relaxed);

                float pan_angle = (span + 1.0f) * (kPi * 0.25f);
                float gain_l = cfire::pmath::cos(pan_angle) * svol;
                float gain_r = cfire::pmath::sin(pan_angle) * svol;
                double step = (static_cast<double>(sd.sample_rate) / static_cast<double>(std::max<std::int32_t>(1, sample_rate))) * static_cast<double>(spitch);

                for (std::int32_t f = 0; f < frames; ++f) {
                    std::int32_t idx0 = static_cast<std::int32_t>(v.cursor_frame);
                    if (idx0 >= total_frames) {
                        if (loop) {
                            v.cursor_frame = cfire::pmath::fmod_d(v.cursor_frame, static_cast<double>(total_frames));
                            idx0 = static_cast<std::int32_t>(v.cursor_frame);
                        } else {
                            v.active = false;
                            break;
                        }
                    }
                    std::int32_t idx1 = (idx0 + 1 < total_frames) ? (idx0 + 1) : (loop ? 0 : idx0);
                    float frac = static_cast<float>(v.cursor_frame - static_cast<double>(idx0));
                    float s_l = 0.0f;
                    float s_r = 0.0f;
                    if (sd.channels == 1) {
                        float s0 = sd.samples[static_cast<std::size_t>(idx0)];
                        float s1 = sd.samples[static_cast<std::size_t>(idx1)];
                        s_l = s0 + (s1 - s0) * frac;
                        s_r = s_l;
                    } else {
                        float l0 = sd.samples[static_cast<std::size_t>(idx0 * 2)];
                        float r0 = sd.samples[static_cast<std::size_t>(idx0 * 2 + 1)];
                        float l1 = sd.samples[static_cast<std::size_t>(idx1 * 2)];
                        float r1 = sd.samples[static_cast<std::size_t>(idx1 * 2 + 1)];
                        s_l = l0 + (l1 - l0) * frac;
                        s_r = r0 + (r1 - r0) * frac;
                    }
                    out_stereo[f * 2] += s_l * gain_l;
                    out_stereo[f * 2 + 1] += s_r * gain_r;
                    v.cursor_frame += step;
                }
            }

            for (auto* st : streams) {
                if (st && !st->closed.load(std::memory_order_relaxed)) {
                    if (st->pop_stereo_add(out_stereo, frames, sample_rate) > 0) {
                        any_active = true;
                    }
                }
            }
        }

        float sum_sq = 0.0f;
        float pk = 0.0f;
        std::int32_t total_samples = frames * 2;
        for (std::int32_t i = 0; i < total_samples; ++i) {
            float s = std::clamp(out_stereo[i] * mvol, -1.0f, 1.0f);
            out_stereo[i] = s;
            sum_sq += s * s;
            float as = std::abs(s);
            if (as > pk) pk = as;
        }
        if (total_samples > 0) {
            float rms = std::sqrt(sum_sq / static_cast<float>(total_samples));
            float prev_rms = master_rms.load(std::memory_order_relaxed);
            float prev_pk = master_peak.load(std::memory_order_relaxed);
            master_rms.store(std::max(rms, prev_rms * 0.75f), std::memory_order_relaxed);
            master_peak.store(std::max(pk, prev_pk * 0.75f), std::memory_order_relaxed);
        }

        const std::int64_t suspend_ms = idle_suspend_ms.load(std::memory_order_relaxed);
        if (suspend_ms > 0) {
            if (any_active || pk >= 1e-5f) {
                idle_frames.store(0, std::memory_order_relaxed);
            } else {
                const std::int64_t acc = idle_frames.fetch_add(frames, std::memory_order_relaxed) + frames;
                const std::int64_t sr64 = static_cast<std::int64_t>(std::max<std::int32_t>(1, sample_rate));
                if ((acc * 1000LL) >= (suspend_ms * sr64)) {
                    if (!suspended_for_idle.exchange(true, std::memory_order_relaxed)) {
#if CFIRE_TARGET_IOS && defined(CFIRE_IOS_AUDIO_SWIFT)
                        if (!headless.load(std::memory_order_relaxed)) {
                            cfire_ios_audio_pause();
                        }
#endif
                    }
                }
            }
        }
    }

#if defined(__APPLE__)
    static void apple_queue_cb(void* user_data, AudioQueueRef q, AudioQueueBufferRef buf) noexcept {
        auto* eng = static_cast<Engine*>(user_data);
        if (!eng || !buf) return;
        std::int32_t frames = static_cast<std::int32_t>(buf->mAudioDataBytesCapacity / (2 * sizeof(float)));
        auto* out = static_cast<float*>(buf->mAudioData);
        if (eng->ready.load(std::memory_order_relaxed) && !eng->suspended_for_idle.load(std::memory_order_relaxed)) {
            eng->mix_frames(out, frames);
        } else {
            std::memset(out, 0, buf->mAudioDataBytesCapacity);
        }
        buf->mAudioDataByteSize = static_cast<UInt32>(frames * 2 * sizeof(float));
        AudioQueueEnqueueBuffer(q, buf, 0, nullptr);
    }
#elif defined(_WIN32)
    static void win_audio_thread(Engine* eng) noexcept {
        if (!eng) return;
        float scratch[kWinBufferFrames * 2]{};
        int idx = 0;
        while (eng->win_thread_running.load(std::memory_order_relaxed)) {
            if (eng->suspended_for_idle.load(std::memory_order_relaxed)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
                continue;
            }
            WAVEHDR& hdr = eng->win_hdrs[idx];
            if (eng->win_submitted[idx] && ((hdr.dwFlags & WHDR_DONE) == 0)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                continue;
            }
            eng->mix_frames(scratch, kWinBufferFrames);
            auto& pcm = eng->win_pcm[idx];
            for (int i = 0; i < kWinBufferFrames * 2; ++i) {
                float s = std::clamp(scratch[i], -1.0f, 1.0f);
                pcm[static_cast<std::size_t>(i)] = static_cast<std::int16_t>(s * 32767.0f);
            }
            if (::waveOutWrite(eng->h_wave_out, &hdr, sizeof(WAVEHDR)) == MMSYSERR_NOERROR) {
                eng->win_submitted[idx] = true;
            }
            idx = (idx + 1) % kWinNumBuffers;
        }
    }
#elif defined(__linux__)
    using snd_pcm_open_fn = int (*)(void**, const char*, int, int);
    using snd_pcm_set_params_fn = int (*)(void*, int, int, unsigned int, unsigned int, int, unsigned int);
    using snd_pcm_writei_fn = long (*)(void*, const void*, unsigned long);
    using snd_pcm_recover_fn = int (*)(void*, int, int);
    using snd_pcm_close_fn = int (*)(void*);
    using snd_config_free_fn = int (*)();

    snd_pcm_writei_fn fn_writei = nullptr;
    snd_pcm_recover_fn fn_recover = nullptr;
    snd_pcm_close_fn fn_close = nullptr;

    void close_alsa_linux() noexcept {
        if (pcm_handle && fn_close) {
            fn_close(pcm_handle);
            pcm_handle = nullptr;
        }
        if (asound_handle) {
            if (auto fn_free_cfg = reinterpret_cast<snd_config_free_fn>(dlsym(asound_handle, "snd_config_update_free_global"))) {
                (void)fn_free_cfg();
            }
            dlclose(asound_handle);
            asound_handle = nullptr;
        }
        fn_writei = nullptr;
        fn_recover = nullptr;
        fn_close = nullptr;
    }

    static auto linux_audio_thread(void* arg) noexcept -> void* {
        auto* eng = static_cast<Engine*>(arg);
        float buf[1024 * 2];
        while (eng->thread_running.load(std::memory_order_relaxed)) {
            eng->mix_frames(buf, 1024);
            if (eng->pcm_handle && eng->fn_writei) {
                long written = eng->fn_writei(eng->pcm_handle, buf, 1024);
                if (written < 0 && eng->fn_recover) {
                    (void)eng->fn_recover(eng->pcm_handle, static_cast<int>(written), 1);
                }
            } else {
                struct timespec ts{0, 15 * 1000 * 1000};
                nanosleep(&ts, nullptr);
            }
        }
        return nullptr;
    }
#endif
};

Engine& engine() noexcept {
    static Engine eng{};
    return eng;
}

void wake_if_idle_suspended() noexcept {
    auto& eng = engine();
    eng.idle_frames.store(0, std::memory_order_relaxed);
    if (eng.suspended_for_idle.exchange(false, std::memory_order_relaxed)) {
#if CFIRE_TARGET_IOS && defined(CFIRE_IOS_AUDIO_SWIFT)
        if (!eng.headless.load(std::memory_order_relaxed)) {
            cfire_ios_audio_resume();
        }
#endif
    }
}

#if CFIRE_TARGET_IOS && defined(CFIRE_IOS_AUDIO_SWIFT)
void ios_audio_pull_cb(float* out_l, float* out_r, std::int32_t frames) noexcept {
    if (!out_l || frames <= 0) return;
    auto& eng = engine();
    if (!eng.ready.load(std::memory_order_relaxed)) {
        std::memset(out_l, 0, static_cast<std::size_t>(frames) * sizeof(float));
        if (out_r) std::memset(out_r, 0, static_cast<std::size_t>(frames) * sizeof(float));
        return;
    }
    float scratch[512 * 2];
    std::int32_t offset = 0;
    while (offset < frames) {
        std::int32_t chunk = std::min<std::int32_t>(512, frames - offset);
        eng.mix_frames(scratch, chunk);
        for (std::int32_t i = 0; i < chunk; ++i) {
            out_l[offset + i] = scratch[i * 2];
            if (out_r) {
                out_r[offset + i] = scratch[i * 2 + 1];
            }
        }
        offset += chunk;
    }
}
#endif

#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
void wasm_pump_audio() noexcept {
    auto& eng = engine();
    if (!eng.ready.load(std::memory_order_relaxed) || eng.headless.load(std::memory_order_relaxed)) return;
    float temp[1024 * 2];
    eng.mix_frames(temp, 1024);
    cfire_web_audio_push(temp, 1024, eng.sample_rate);
}
#endif

cfire_audio_wave_buf pack_wave(const std::vector<float>& samples, int32_t sr, int32_t ch) {
    cfire_audio_wave_buf wb{};
    wb.sample_rate = sr;
    wb.channels = ch;
    std::size_t byte_len = samples.size() * sizeof(float);
    if (byte_len > 0) {
        wb.pcm_f32 = cfire_owned_bytes_copy(reinterpret_cast<const std::uint8_t*>(samples.data()), byte_len);
    }
    return wb;
}

void apply_adsr_impl(
    float* samples,
    std::size_t sample_count,
    std::int32_t sample_rate,
    std::int32_t channels,
    float attack_sec,
    float decay_sec,
    float sustain_level,
    float release_sec
) noexcept {
    if (!samples || channels <= 0 || sample_rate <= 0) return;
    std::int32_t frames = static_cast<std::int32_t>(sample_count / static_cast<std::size_t>(channels));
    if (frames <= 0) return;
    float sr = static_cast<float>(sample_rate);
    std::int32_t att_f = std::max(0, static_cast<std::int32_t>(attack_sec * sr));
    std::int32_t dec_f = std::max(0, static_cast<std::int32_t>(decay_sec * sr));
    std::int32_t rel_f = std::max(0, static_cast<std::int32_t>(release_sec * sr));
    float sus = std::clamp(sustain_level, 0.0f, 1.0f);
    std::int32_t rel_start = std::max(0, frames - rel_f);

    for (std::int32_t f = 0; f < frames; ++f) {
        float env = sus;
        if (f < att_f && att_f > 0) {
            env = static_cast<float>(f) / static_cast<float>(att_f);
        } else if (f < att_f + dec_f && dec_f > 0) {
            float t = static_cast<float>(f - att_f) / static_cast<float>(dec_f);
            env = 1.0f + (sus - 1.0f) * t;
        }
        if (f >= rel_start && rel_f > 0) {
            float t = static_cast<float>(f - rel_start) / static_cast<float>(rel_f);
            env *= std::max(0.0f, 1.0f - t);
        }
        for (std::int32_t c = 0; c < channels; ++c) {
            samples[static_cast<std::size_t>(f * channels + c)] *= env;
        }
    }
}

cfire_audio_wave_buf gen_tone_impl(int32_t kind, float freq_hz, float duration_sec, float volume, int32_t sample_rate) {
    int32_t sr = std::max<int32_t>(8000, sample_rate);
    int32_t frames = std::max<int32_t>(1, static_cast<int32_t>(duration_sec * static_cast<float>(sr)));
    std::vector<float> samples(static_cast<std::size_t>(frames * 2));
    float phase = 0.0f;
    float phase_inc = std::max(1.0f, freq_hz) / static_cast<float>(sr);
    float gain = std::clamp(volume, 0.0f, 1.0f);
    OscNoiseState st{};
    st.rng = 0x12345678u;
    for (int32_t f = 0; f < frames; ++f) {
        float s = sample_oscillator_blep(kind, phase, phase_inc, st) * gain;
        samples[static_cast<std::size_t>(f * 2)] = s;
        samples[static_cast<std::size_t>(f * 2 + 1)] = s;
        phase += phase_inc;
    }
    apply_adsr_impl(samples.data(), samples.size(), sr, 2, 0.005f, 0.02f, 0.85f, std::min(0.04f, duration_sec * 0.25f));
    return pack_wave(samples, sr, 2);
}

cfire_audio_wave_buf gen_chirp_impl(
    float start_hz, float end_hz, float duration_sec, int32_t kind, float volume, int32_t sample_rate
) {
    int32_t sr = std::max<int32_t>(8000, sample_rate);
    int32_t frames = std::max<int32_t>(1, static_cast<int32_t>(duration_sec * static_cast<float>(sr)));
    std::vector<float> samples(static_cast<std::size_t>(frames * 2));
    float phase = 0.0f;
    float gain = std::clamp(volume, 0.0f, 1.0f);
    OscNoiseState st{};
    st.rng = 0x87654321u;
    for (int32_t f = 0; f < frames; ++f) {
        float t = static_cast<float>(f) / static_cast<float>(std::max<int32_t>(1, frames - 1));
        float freq = start_hz + (end_hz - start_hz) * t;
        float phase_inc = std::max(1.0f, freq) / static_cast<float>(sr);
        float s = sample_oscillator_blep(kind, phase, phase_inc, st) * gain;
        samples[static_cast<std::size_t>(f * 2)] = s;
        samples[static_cast<std::size_t>(f * 2 + 1)] = s;
        phase += phase_inc;
    }
    apply_adsr_impl(samples.data(), samples.size(), sr, 2, 0.003f, 0.02f, 0.8f, std::min(0.05f, duration_sec * 0.3f));
    return pack_wave(samples, sr, 2);
}

} // namespace

extern "C" {

cfire_status_t cfire_audio_init(int32_t sample_rate, int32_t channels, cfire_error* out_err) {
    (void)out_err;
    auto& eng = engine();
    if (eng.ready.load(std::memory_order_relaxed)) {
        return CFIRE_OK;
    }
    eng.sample_rate = std::clamp<int32_t>(sample_rate, 8000, 96000);
    eng.channels = std::clamp<int32_t>(channels, 1, 2);

    const char* hl_env = std::getenv("CFIRE_HEADLESS_TEST");
    bool force_headless = (hl_env != nullptr && std::string_view(hl_env) == "1");
    eng.headless.store(force_headless, std::memory_order_relaxed);

    if (!force_headless) {
#if defined(__APPLE__)
#if CFIRE_TARGET_IOS && defined(CFIRE_IOS_AUDIO_SWIFT)
        cfire_ios_audio_set_session_mode(eng.session_mode.load(std::memory_order_relaxed));
        eng.ready.store(true, std::memory_order_relaxed);
        if (cfire_ios_audio_start(eng.sample_rate, &ios_audio_pull_cb) != 0) {
            return CFIRE_OK;
        }
        eng.ready.store(false, std::memory_order_relaxed);
        eng.headless.store(true, std::memory_order_relaxed);
#else
#if CFIRE_TARGET_IOS
        activate_ios_audio_session(eng.session_mode.load(std::memory_order_relaxed));
#endif
        AudioStreamBasicDescription fmt{};
        fmt.mSampleRate = static_cast<Float64>(eng.sample_rate);
        fmt.mFormatID = kAudioFormatLinearPCM;
        fmt.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
        fmt.mBitsPerChannel = 32;
        fmt.mChannelsPerFrame = 2;
        fmt.mBytesPerFrame = 2 * sizeof(float);
        fmt.mFramesPerPacket = 1;
        fmt.mBytesPerPacket = fmt.mBytesPerFrame;

        OSStatus st = AudioQueueNewOutput(&fmt, Engine::apple_queue_cb, &eng, nullptr, nullptr, 0, &eng.queue);
        if (st == noErr && eng.queue != nullptr) {
            eng.ready.store(true, std::memory_order_relaxed);
            UInt32 buf_bytes = Engine::kBufferFrames * fmt.mBytesPerFrame;
            for (int i = 0; i < Engine::kNumBuffers; ++i) {
                AudioQueueAllocateBuffer(eng.queue, buf_bytes, &eng.buffers[i]);
                if (eng.buffers[i]) {
                    std::memset(eng.buffers[i]->mAudioData, 0, buf_bytes);
                    eng.buffers[i]->mAudioDataByteSize = buf_bytes;
                    AudioQueueEnqueueBuffer(eng.queue, eng.buffers[i], 0, nullptr);
                }
            }
            AudioQueueStart(eng.queue, nullptr);
            return CFIRE_OK;
        }
        eng.headless.store(true, std::memory_order_relaxed);
#endif
#elif defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
        cfire_web_audio_init(eng.sample_rate);
#elif defined(_WIN32)
        WAVEFORMATEX wfx{};
        wfx.wFormatTag = WAVE_FORMAT_PCM;
        wfx.nChannels = 2;
        wfx.nSamplesPerSec = static_cast<DWORD>(eng.sample_rate);
        wfx.wBitsPerSample = 16;
        wfx.nBlockAlign = static_cast<WORD>(wfx.nChannels * (wfx.wBitsPerSample / 8));
        wfx.nAvgBytesPerSec = wfx.nSamplesPerSec * wfx.nBlockAlign;
        wfx.cbSize = 0;

        if (::waveOutOpen(&eng.h_wave_out, WAVE_MAPPER, &wfx, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR &&
            eng.h_wave_out != nullptr) {
            bool all_ok = true;
            const std::size_t buf_samples = static_cast<std::size_t>(Engine::kWinBufferFrames * 2);
            const DWORD buf_bytes = static_cast<DWORD>(buf_samples * sizeof(std::int16_t));
            for (int i = 0; i < Engine::kWinNumBuffers; ++i) {
                eng.win_pcm[i].assign(buf_samples, 0);
                std::memset(&eng.win_hdrs[i], 0, sizeof(WAVEHDR));
                eng.win_hdrs[i].lpData = reinterpret_cast<LPSTR>(eng.win_pcm[i].data());
                eng.win_hdrs[i].dwBufferLength = buf_bytes;
                eng.win_submitted[i] = false;
                if (::waveOutPrepareHeader(eng.h_wave_out, &eng.win_hdrs[i], sizeof(WAVEHDR)) == MMSYSERR_NOERROR) {
                    eng.win_prepared[i] = true;
                } else {
                    eng.win_prepared[i] = false;
                    all_ok = false;
                }
            }
            if (all_ok) {
                eng.ready.store(true, std::memory_order_relaxed);
                eng.win_thread_running.store(true, std::memory_order_relaxed);
                eng.win_thread = std::thread(Engine::win_audio_thread, &eng);
                return CFIRE_OK;
            }
            for (int i = 0; i < Engine::kWinNumBuffers; ++i) {
                if (eng.win_prepared[i]) {
                    ::waveOutUnprepareHeader(eng.h_wave_out, &eng.win_hdrs[i], sizeof(WAVEHDR));
                    eng.win_prepared[i] = false;
                }
            }
            ::waveOutClose(eng.h_wave_out);
            eng.h_wave_out = nullptr;
        }
        eng.headless.store(true, std::memory_order_relaxed);
#elif defined(__linux__)
        eng.asound_handle = dlopen("libasound.so.2", RTLD_LAZY);
        if (eng.asound_handle) {
            auto fn_open = reinterpret_cast<Engine::snd_pcm_open_fn>(dlsym(eng.asound_handle, "snd_pcm_open"));
            auto fn_params = reinterpret_cast<Engine::snd_pcm_set_params_fn>(dlsym(eng.asound_handle, "snd_pcm_set_params"));
            eng.fn_writei = reinterpret_cast<Engine::snd_pcm_writei_fn>(dlsym(eng.asound_handle, "snd_pcm_writei"));
            eng.fn_recover = reinterpret_cast<Engine::snd_pcm_recover_fn>(dlsym(eng.asound_handle, "snd_pcm_recover"));
            eng.fn_close = reinterpret_cast<Engine::snd_pcm_close_fn>(dlsym(eng.asound_handle, "snd_pcm_close"));
            if (fn_open && fn_params && eng.fn_writei &&
                fn_open(&eng.pcm_handle, "default", 0, 0) == 0 &&
                fn_params(eng.pcm_handle, 14, 3, 2, static_cast<unsigned int>(eng.sample_rate), 1, 40000) == 0) {
                eng.ready.store(true, std::memory_order_relaxed);
                eng.thread_running.store(true, std::memory_order_relaxed);
                pthread_create(&eng.audio_thread, nullptr, Engine::linux_audio_thread, &eng);
                return CFIRE_OK;
            }
        }
        eng.close_alsa_linux();
        eng.headless.store(true, std::memory_order_relaxed);
#else
        eng.headless.store(true, std::memory_order_relaxed);
#endif
    }

    eng.ready.store(true, std::memory_order_relaxed);
    return CFIRE_OK;
}

void cfire_audio_close(void) {
    auto& eng = engine();
    if (!eng.ready.exchange(false, std::memory_order_relaxed)) return;
#if defined(__APPLE__)
#if CFIRE_TARGET_IOS && defined(CFIRE_IOS_AUDIO_SWIFT)
    cfire_ios_audio_stop();
#endif
    if (eng.queue) {
        AudioQueueStop(eng.queue, true);
        AudioQueueDispose(eng.queue, true);
        eng.queue = nullptr;
    }
#elif defined(_WIN32)
    if (eng.win_thread_running.exchange(false, std::memory_order_relaxed)) {
        if (eng.win_thread.joinable()) eng.win_thread.join();
    }
    if (eng.h_wave_out) {
        ::waveOutReset(eng.h_wave_out);
        for (int i = 0; i < Engine::kWinNumBuffers; ++i) {
            if (eng.win_prepared[i]) {
                ::waveOutUnprepareHeader(eng.h_wave_out, &eng.win_hdrs[i], sizeof(WAVEHDR));
                eng.win_prepared[i] = false;
            }
            eng.win_submitted[i] = false;
            eng.win_pcm[i].clear();
        }
        ::waveOutClose(eng.h_wave_out);
        eng.h_wave_out = nullptr;
    }
#elif defined(__linux__)
    if (eng.thread_running.exchange(false, std::memory_order_relaxed)) {
        pthread_join(eng.audio_thread, nullptr);
    }
    eng.close_alsa_linux();
#endif
    std::vector<cfire_audio_sound_s*> old_voices;
    std::vector<cfire_audio_stream_s*> old_streams;
    {
        std::lock_guard<std::mutex> lock(eng.mtx);
        for (auto& v : eng.voices) {
            if (v.data) old_voices.push_back(v.data);
        }
        eng.voices.clear();
        old_streams.swap(eng.streams);
        eng.master_rms.store(0.0f, std::memory_order_relaxed);
        eng.master_peak.store(0.0f, std::memory_order_relaxed);
    }
    for (auto* s : old_voices) cfire_audio_sound_release(s);
    for (auto* st : old_streams) cfire_audio_stream_release(st);
}

bool cfire_audio_is_ready(void) {
    return engine().ready.load(std::memory_order_relaxed);
}

bool cfire_audio_has_hardware_output(void) {
    const auto& eng = engine();
    return eng.ready.load(std::memory_order_relaxed) && !eng.headless.load(std::memory_order_relaxed);
}

void cfire_audio_set_session_mode(int32_t mode) {
    auto& eng = engine();
    eng.session_mode.store(mode, std::memory_order_relaxed);
#if CFIRE_TARGET_IOS
    if (!eng.headless.load(std::memory_order_relaxed)) {
#if defined(CFIRE_IOS_AUDIO_SWIFT)
        cfire_ios_audio_set_session_mode(mode);
#else
        if (eng.ready.load(std::memory_order_relaxed)) {
            activate_ios_audio_session(mode);
        }
#endif
    }
#endif
}

void cfire_audio_set_idle_suspend_ms(int64_t ms) {
    auto& eng = engine();
    std::int64_t clamped = ms <= 0 ? 0 : ms;
    eng.idle_suspend_ms.store(clamped, std::memory_order_relaxed);
    if (clamped == 0) {
        wake_if_idle_suspended();
    } else {
        eng.idle_frames.store(0, std::memory_order_relaxed);
    }
}

void cfire_audio_set_master_volume(float vol) {
    engine().master_vol.store(std::clamp(vol, 0.0f, 1.0f), std::memory_order_relaxed);
}

float cfire_audio_master_volume(void) {
    return engine().master_vol.load(std::memory_order_relaxed);
}

void cfire_audio_step_mixer(int32_t frames) {
    auto& eng = engine();
    if (!eng.ready.load(std::memory_order_relaxed)) return;
    std::int32_t f = std::clamp<int32_t>(frames, 1, 4096);
    std::vector<float> scratch(static_cast<std::size_t>(f * 2));
    eng.mix_frames(scratch.data(), f);
}

float cfire_audio_rms_level(void) {
    auto& eng = engine();
    if (eng.headless.load(std::memory_order_relaxed)) {
        cfire_audio_step_mixer(128);
    }
    return eng.master_rms.load(std::memory_order_relaxed);
}

float cfire_audio_peak_level(void) {
    auto& eng = engine();
    if (eng.headless.load(std::memory_order_relaxed)) {
        cfire_audio_step_mixer(128);
    }
    return eng.master_peak.load(std::memory_order_relaxed);
}

int64_t cfire_audio_monotonic_ms(void) {
    auto now = std::chrono::steady_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}

void cfire_audio_wave_apply_adsr(
    float* samples, size_t sample_count, int32_t sample_rate, int32_t channels,
    float attack_sec, float decay_sec, float sustain_level, float release_sec
) {
    apply_adsr_impl(samples, sample_count, sample_rate, channels, attack_sec, decay_sec, sustain_level, release_sec);
}

void cfire_audio_wave_mix_tone_burst(
    float* samples, size_t sample_count, int32_t sample_rate, int32_t channels,
    float start_sec, float duration_sec, float start_hz, float end_hz,
    float amp, float decay_rate, int32_t kind
) {
    if (!samples || channels <= 0 || sample_rate <= 0 || duration_sec <= 0.0f) return;
    std::int32_t total = static_cast<std::int32_t>(sample_count / static_cast<std::size_t>(channels));
    if (total <= 0) return;
    float sr = static_cast<float>(sample_rate);
    std::int32_t start_f = std::max<std::int32_t>(0, static_cast<std::int32_t>(start_sec * sr));
    std::int32_t len_f = std::max<std::int32_t>(1, static_cast<std::int32_t>(duration_sec * sr));
    std::int32_t end_f = std::min(total, start_f + len_f);
    if (start_f >= end_f) return;

    float phase = 0.0f;
    OscNoiseState st{};
    st.rng = 0x2468ACE1u;
    float atk_sec = std::min(0.004f, duration_sec * 0.25f);
    for (std::int32_t f = start_f; f < end_f; ++f) {
        float local_t = static_cast<float>(f - start_f) / sr;
        float norm_t = static_cast<float>(f - start_f) / static_cast<float>(std::max<std::int32_t>(1, len_f));
        float freq = start_hz + (end_hz - start_hz) * norm_t;
        float phase_inc = std::max(1.0f, freq) / sr;
        float env = cfire::pmath::exp(-std::max(0.0f, decay_rate) * local_t);
        if (atk_sec > 0.0f && local_t < atk_sec) env *= (local_t / atk_sec);
        float osc = sample_oscillator_blep(kind, phase, phase_inc, st);
        float val = osc * amp * env;
        for (std::int32_t c = 0; c < channels; ++c) {
            samples[static_cast<std::size_t>(f * channels + c)] += val;
        }
        phase += phase_inc;
    }
}

void cfire_audio_wave_mix_noise_burst(
    float* samples, size_t sample_count, int32_t sample_rate, int32_t channels,
    float start_sec, float duration_sec, float amp, float decay_rate, uint32_t seed
) {
    if (!samples || channels <= 0 || sample_rate <= 0 || duration_sec <= 0.0f) return;
    std::int32_t total = static_cast<std::int32_t>(sample_count / static_cast<std::size_t>(channels));
    if (total <= 0) return;
    float sr = static_cast<float>(sample_rate);
    std::int32_t start_f = std::max<std::int32_t>(0, static_cast<std::int32_t>(start_sec * sr));
    std::int32_t len_f = std::max<std::int32_t>(1, static_cast<std::int32_t>(duration_sec * sr));
    std::int32_t end_f = std::min(total, start_f + len_f);
    if (start_f >= end_f) return;

    std::uint32_t rng = seed != 0u ? seed : 0x51A7F00Du;
    float atk_sec = std::min(0.002f, duration_sec * 0.2f);
    for (std::int32_t f = start_f; f < end_f; ++f) {
        float local_t = static_cast<float>(f - start_f) / sr;
        float env = cfire::pmath::exp(-std::max(0.0f, decay_rate) * local_t);
        if (atk_sec > 0.0f && local_t < atk_sec) env *= (local_t / atk_sec);
        rng = rng * 1664525u + 1013904223u;
        float n = static_cast<float>(rng & 0x00FFFFFFu) / static_cast<float>(0x00800000u) - 1.0f;
        float val = n * amp * env;
        for (std::int32_t c = 0; c < channels; ++c) {
            samples[static_cast<std::size_t>(f * channels + c)] += val;
        }
    }
}

void cfire_audio_wave_clamp_samples(float* samples, size_t sample_count, float limit) {
    if (!samples) return;
    float lim = std::clamp(limit, 0.05f, 1.0f);
    for (std::size_t i = 0; i < sample_count; ++i) {
        if (samples[i] > lim) samples[i] = lim;
        else if (samples[i] < -lim) samples[i] = -lim;
    }
}

cfire_audio_wave_buf cfire_audio_create_wave(float duration_sec, int32_t sample_rate, int32_t channels) {
    int32_t sr = std::clamp<int32_t>(sample_rate, 8000, 96000);
    int32_t ch = std::clamp<int32_t>(channels, 1, 2);
    int32_t frames = std::max<int32_t>(1, static_cast<int32_t>(duration_sec * static_cast<float>(sr)));
    std::vector<float> samples(static_cast<std::size_t>(frames * ch), 0.0f);
    return pack_wave(samples, sr, ch);
}

cfire_audio_wave_buf cfire_audio_gen_tone(
    int32_t kind, float freq_hz, float duration_sec, float volume, int32_t sample_rate
) {
    return gen_tone_impl(kind, freq_hz, duration_sec, volume, sample_rate);
}

void cfire_audio_create_wave_out(float duration_sec, int32_t sample_rate, int32_t channels, cfire_owned_bytes* out_pcm, int32_t* out_sr, int32_t* out_ch) {
    cfire_audio_wave_buf wb = cfire_audio_create_wave(duration_sec, sample_rate, channels);
    if (out_sr) *out_sr = wb.sample_rate;
    if (out_ch) *out_ch = wb.channels;
    if (out_pcm) *out_pcm = wb.pcm_f32;
    else cfire_owned_bytes_free(&wb.pcm_f32);
}

void cfire_audio_gen_tone_out(int32_t kind, float freq_hz, float duration_sec, float volume, int32_t sample_rate, cfire_owned_bytes* out_pcm, int32_t* out_sr, int32_t* out_ch) {
    cfire_audio_wave_buf wb = cfire_audio_gen_tone(kind, freq_hz, duration_sec, volume, sample_rate);
    if (out_sr) *out_sr = wb.sample_rate;
    if (out_ch) *out_ch = wb.channels;
    if (out_pcm) *out_pcm = wb.pcm_f32;
    else cfire_owned_bytes_free(&wb.pcm_f32);
}

void cfire_audio_gen_chirp_out(float start_hz, float end_hz, float duration_sec, int32_t kind, float volume, int32_t sample_rate, cfire_owned_bytes* out_pcm, int32_t* out_sr, int32_t* out_ch) {
    cfire_audio_wave_buf wb = cfire_audio_gen_chirp(start_hz, end_hz, duration_sec, kind, volume, sample_rate);
    if (out_sr) *out_sr = wb.sample_rate;
    if (out_ch) *out_ch = wb.channels;
    if (out_pcm) *out_pcm = wb.pcm_f32;
    else cfire_owned_bytes_free(&wb.pcm_f32);
}

void cfire_audio_gen_sfx_out(int32_t preset, int32_t sample_rate, cfire_owned_bytes* out_pcm, int32_t* out_sr, int32_t* out_ch) {
    cfire_audio_wave_buf wb = cfire_audio_gen_sfx(preset, sample_rate);
    if (out_sr) *out_sr = wb.sample_rate;
    if (out_ch) *out_ch = wb.channels;
    if (out_pcm) *out_pcm = wb.pcm_f32;
    else cfire_owned_bytes_free(&wb.pcm_f32);
}

cfire_status_t cfire_audio_decode_wav_out(cfire_bytes_view data, cfire_owned_bytes* out_pcm, int32_t* out_sr, int32_t* out_ch, cfire_error* out_err) {
    cfire_audio_wave_buf wb{};
    cfire_status_t st = cfire_audio_decode_wav(data, &wb, out_err);
    if (st != CFIRE_OK) {
        cfire_owned_bytes_free(&wb.pcm_f32);
        return st;
    }
    if (out_sr) *out_sr = wb.sample_rate;
    if (out_ch) *out_ch = wb.channels;
    if (out_pcm) *out_pcm = wb.pcm_f32;
    else cfire_owned_bytes_free(&wb.pcm_f32);
    return CFIRE_OK;
}

cfire_audio_wave_buf cfire_audio_gen_chirp(
    float start_hz, float end_hz, float duration_sec, int32_t kind, float volume, int32_t sample_rate
) {
    return gen_chirp_impl(start_hz, end_hz, duration_sec, kind, volume, sample_rate);
}

cfire_audio_wave_buf cfire_audio_gen_sfx(int32_t preset, int32_t sample_rate) {
    switch (preset) {
        case 0: { // Tap
            auto wb = gen_chirp_impl(420.0f, 140.0f, 0.035f, 0, 0.45f, sample_rate);
            apply_adsr_impl(reinterpret_cast<float*>(wb.pcm_f32.ptr), wb.pcm_f32.len / sizeof(float), wb.sample_rate, wb.channels, 0.001f, 0.01f, 0.4f, 0.02f);
            return wb;
        }
        case 1: { // Coin
            auto w1 = gen_tone_impl(1, 987.77f, 0.07f, 0.35f, sample_rate);
            auto w2 = gen_tone_impl(1, 1318.51f, 0.22f, 0.35f, sample_rate);
            std::vector<float> combined;
            std::size_t n1 = w1.pcm_f32.len / sizeof(float);
            std::size_t n2 = w2.pcm_f32.len / sizeof(float);
            combined.resize(n1 + n2);
            if (n1 > 0) std::memcpy(combined.data(), w1.pcm_f32.ptr, w1.pcm_f32.len);
            if (n2 > 0) std::memcpy(combined.data() + n1, w2.pcm_f32.ptr, w2.pcm_f32.len);
            int32_t sr = w1.sample_rate;
            int32_t ch = w1.channels;
            cfire_owned_bytes_free(&w1.pcm_f32);
            cfire_owned_bytes_free(&w2.pcm_f32);
            apply_adsr_impl(combined.data(), combined.size(), sr, ch, 0.002f, 0.03f, 0.7f, 0.12f);
            return pack_wave(combined, sr, ch);
        }
        case 2: return gen_chirp_impl(1200.0f, 180.0f, 0.16f, 2, 0.4f, sample_rate);
        case 3: { // Explosion
            auto wb = gen_tone_impl(4, 100.0f, 0.45f, 0.6f, sample_rate);
            apply_adsr_impl(reinterpret_cast<float*>(wb.pcm_f32.ptr), wb.pcm_f32.len / sizeof(float), wb.sample_rate, wb.channels, 0.005f, 0.12f, 0.35f, 0.30f);
            return wb;
        }
        case 4: return gen_chirp_impl(330.0f, 1320.0f, 0.28f, 3, 0.45f, sample_rate);
        case 5: return gen_chirp_impl(220.0f, 660.0f, 0.15f, 1, 0.35f, sample_rate);
        case 6: return gen_chirp_impl(880.0f, 440.0f, 0.20f, 3, 0.45f, sample_rate);
        default: break;
    }
    return gen_tone_impl(0, 440.0f, 0.1f, 0.4f, sample_rate);
}

cfire_owned_bytes cfire_audio_encode_wav(
    const float* samples, size_t sample_count, int32_t sample_rate, int32_t channels
) {
    std::int32_t ch = std::clamp<int32_t>(channels, 1, 2);
    std::int32_t sr = std::max<int32_t>(8000, sample_rate);
    std::uint32_t num_samples = static_cast<std::uint32_t>(sample_count);
    std::uint32_t data_bytes = num_samples * static_cast<std::uint32_t>(sizeof(std::int16_t));
    std::uint32_t riff_size = 36u + data_bytes;

    cfire_owned_bytes out = cfire_owned_bytes_alloc(44u + data_bytes);
    auto* p = out.ptr;
    if (!p) return cfire_owned_bytes{nullptr, 0, 0};

    auto write_u16 = [&](std::size_t off, std::uint16_t v) {
        p[off] = static_cast<std::uint8_t>(v & 0xFFu);
        p[off + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFFu);
    };
    auto write_u32 = [&](std::size_t off, std::uint32_t v) {
        p[off] = static_cast<std::uint8_t>(v & 0xFFu);
        p[off + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFFu);
        p[off + 2] = static_cast<std::uint8_t>((v >> 16) & 0xFFu);
        p[off + 3] = static_cast<std::uint8_t>((v >> 24) & 0xFFu);
    };

    std::memcpy(p + 0, "RIFF", 4);
    write_u32(4, riff_size);
    std::memcpy(p + 8, "WAVE", 4);
    std::memcpy(p + 12, "fmt ", 4);
    write_u32(16, 16u);
    write_u16(20, 1u);
    write_u16(22, static_cast<std::uint16_t>(ch));
    write_u32(24, static_cast<std::uint32_t>(sr));
    write_u32(28, static_cast<std::uint32_t>(sr * ch * 2));
    write_u16(32, static_cast<std::uint16_t>(ch * 2));
    write_u16(34, 16u);
    std::memcpy(p + 36, "data", 4);
    write_u32(40, data_bytes);

    std::size_t off = 44;
    for (std::size_t i = 0; i < sample_count; ++i) {
        float clamped = std::clamp(samples ? samples[i] : 0.0f, -1.0f, 1.0f);
        std::int16_t pcm = static_cast<std::int16_t>(clamped * 32767.0f);
        write_u16(off, static_cast<std::uint16_t>(pcm));
        off += 2;
    }
    return out;
}

cfire_status_t cfire_audio_decode_wav(
    cfire_bytes_view data, cfire_audio_wave_buf* out_wave, cfire_error* out_err
) {
    if (!out_wave) return 1;
    *out_wave = cfire_audio_wave_buf{};
    if (!data.ptr || data.len < 44) {
        cfire::abi::set_err(out_err, "WAV decode failed: header shorter than 44 bytes");
        return 1;
    }
    const auto* p = data.ptr;
    auto read_u16 = [&](std::size_t off) -> std::uint16_t {
        return static_cast<std::uint16_t>(p[off] | (static_cast<std::uint16_t>(p[off + 1]) << 8));
    };
    auto read_u32 = [&](std::size_t off) -> std::uint32_t {
        return static_cast<std::uint32_t>(p[off]) |
               (static_cast<std::uint32_t>(p[off + 1]) << 8) |
               (static_cast<std::uint32_t>(p[off + 2]) << 16) |
               (static_cast<std::uint32_t>(p[off + 3]) << 24);
    };
    if (std::memcmp(p, "RIFF", 4) != 0 || std::memcmp(p + 8, "WAVE", 4) != 0) {
        cfire::abi::set_err(out_err, "WAV decode failed: missing RIFF/WAVE magic header");
        return 1;
    }

    std::uint16_t audio_fmt = 0;
    std::uint16_t channels = 0;
    std::uint32_t sample_rate = 0;
    std::uint16_t bits_per_sample = 0;
    std::size_t data_offset = 0;
    std::size_t data_size = 0;

    std::size_t pos = 12;
    while (pos + 8 <= data.len) {
        std::uint32_t chunk_size = read_u32(pos + 4);
        std::size_t body_pos = pos + 8;
        if (body_pos > data.len) break;
        std::size_t avail = data.len - body_pos;
        std::size_t safe_size = std::min<std::size_t>(chunk_size, avail);
        if (std::memcmp(p + pos, "fmt ", 4) == 0 && safe_size >= 16) {
            audio_fmt = read_u16(body_pos);
            channels = read_u16(body_pos + 2);
            sample_rate = read_u32(body_pos + 4);
            bits_per_sample = read_u16(body_pos + 14);
        } else if (std::memcmp(p + pos, "data", 4) == 0) {
            data_offset = body_pos;
            data_size = safe_size;
            break;
        }
        pos = body_pos + chunk_size + (chunk_size & 1u);
    }

    if (channels == 0 || sample_rate == 0 || data_offset == 0) {
        cfire::abi::set_err(out_err, "WAV decode failed: missing fmt or data chunk");
        return 1;
    }
    if (audio_fmt != 1 && audio_fmt != 3) {
        cfire::abi::set_err(out_err, std::format("WAV decode failed: unsupported format tag {}", audio_fmt));
        return 1;
    }

    std::vector<float> samples;
    if (audio_fmt == 1 && bits_per_sample == 16) {
        std::size_t count = data_size / 2;
        samples.resize(count);
        for (std::size_t i = 0; i < count; ++i) {
            auto raw = static_cast<std::int16_t>(read_u16(data_offset + i * 2));
            samples[i] = static_cast<float>(raw) / 32768.0f;
        }
    } else if (audio_fmt == 1 && bits_per_sample == 8) {
        samples.resize(data_size);
        for (std::size_t i = 0; i < data_size; ++i) {
            samples[i] = (static_cast<float>(p[data_offset + i]) - 128.0f) / 128.0f;
        }
    } else if (audio_fmt == 1 && bits_per_sample == 24) {
        std::size_t count = data_size / 3;
        samples.resize(count);
        for (std::size_t i = 0; i < count; ++i) {
            std::size_t b = data_offset + i * 3;
            std::int32_t v = static_cast<std::int32_t>(p[b]) |
                             (static_cast<std::int32_t>(p[b + 1]) << 8) |
                             (static_cast<std::int32_t>(static_cast<std::int8_t>(p[b + 2])) << 16);
            samples[i] = static_cast<float>(v) / 8388608.0f;
        }
    } else if (audio_fmt == 3 && bits_per_sample == 32) {
        std::size_t count = data_size / 4;
        samples.resize(count);
        std::memcpy(samples.data(), p + data_offset, count * sizeof(float));
    } else {
        cfire::abi::set_err(out_err, std::format("WAV decode failed: unsupported bits_per_sample {}", bits_per_sample));
        return 1;
    }

    *out_wave = pack_wave(samples, static_cast<int32_t>(sample_rate), static_cast<int32_t>(channels));
    return CFIRE_OK;
}

cfire_audio_sound_t cfire_audio_sound_from_wave(
    const float* samples, size_t sample_count, int32_t sample_rate, int32_t channels
) {
    auto* sd = new cfire_audio_sound_s{};
    if (samples && sample_count > 0) {
        sd->samples.assign(samples, samples + sample_count);
    }
    sd->sample_rate = std::max<int32_t>(8000, sample_rate);
    sd->channels = std::clamp<int32_t>(channels, 1, 2);
    return sd;
}

void cfire_audio_sound_retain(cfire_audio_sound_t s) {
    if (s) s->refs.fetch_add(1, std::memory_order_relaxed);
}

void cfire_audio_sound_release(cfire_audio_sound_t s) {
    if (s && s->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        delete s;
    }
}

void cfire_audio_sound_play(cfire_audio_sound_t s) {
    if (!s) return;
    auto& eng = engine();
    if (!eng.ready.load(std::memory_order_relaxed)) {
        cfire_error ignore{};
        (void)cfire_audio_init(48000, 2, &ignore);
        cfire_error_free(&ignore);
    }
    wake_if_idle_suspended();
#if CFIRE_TARGET_IOS && defined(CFIRE_IOS_AUDIO_SWIFT)
    if (!eng.headless.load(std::memory_order_relaxed)) {
        cfire_ios_audio_ensure_running();
    }
#endif
    {
        std::lock_guard<std::mutex> lock(eng.mtx);
        bool placed = false;
        for (auto& v : eng.voices) {
            if (!v.active) {
                if (v.data != s) {
                    if (v.data) cfire_audio_sound_release(v.data);
                    cfire_audio_sound_retain(s);
                    v.data = s;
                }
                v.cursor_frame = 0.0;
                v.paused = false;
                v.active = true;
                v.use_overrides = false;
                v.gain_override = 1.0f;
                v.pitch_override = 1.0f;
                v.pan_override = 0.0f;
                placed = true;
                break;
            }
        }
        if (!placed && eng.voices.size() < 64) {
            cfire_audio_sound_retain(s);
            eng.voices.push_back(ActiveVoice{s, 0.0, false, true, false, 1.0f, 1.0f, 0.0f});
        }
    }
    if (eng.headless.load(std::memory_order_relaxed)) {
        cfire_audio_step_mixer(256);
    }
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    wasm_pump_audio();
#endif
}

void cfire_audio_sound_play_ex(
    cfire_audio_sound_t s,
    float volume,
    float pitch,
    float pan,
    float pitch_jitter_semis,
    float gain_jitter_db,
    uint32_t seed
) {
    if (!s) return;
    auto& eng = engine();
    if (!eng.ready.load(std::memory_order_relaxed)) {
        cfire_error ignore{};
        (void)cfire_audio_init(48000, 2, &ignore);
        cfire_error_free(&ignore);
    }
    wake_if_idle_suspended();
#if CFIRE_TARGET_IOS && defined(CFIRE_IOS_AUDIO_SWIFT)
    if (!eng.headless.load(std::memory_order_relaxed)) {
        cfire_ios_audio_ensure_running();
    }
#endif
    std::uint32_t rng = seed;
    if (rng == 0u) {
        rng = g_play_jitter_seq.fetch_add(0x7F4A7C15u, std::memory_order_relaxed);
        if (rng == 0u) rng = 0x51A7F00Du;
    }
    auto next_signed = [&]() noexcept -> float {
        rng = rng * 1664525u + 1013904223u;
        return static_cast<float>(rng & 0x00FFFFFFu) / static_cast<float>(0x00800000u) - 1.0f;
    };
    float p_jit = std::isfinite(pitch_jitter_semis) ? std::max(0.0f, pitch_jitter_semis) : 0.0f;
    float g_jit = std::isfinite(gain_jitter_db) ? std::max(0.0f, gain_jitter_db) : 0.0f;
    float semi_delta = p_jit > 0.0f ? next_signed() * p_jit : 0.0f;
    float db_delta = g_jit > 0.0f ? next_signed() * g_jit : 0.0f;

    float safe_vol = std::isfinite(volume) ? volume : 1.0f;
    float safe_pitch = std::isfinite(pitch) ? pitch : 1.0f;
    float safe_pan = std::isfinite(pan) ? pan : 0.0f;
    float final_gain = std::clamp(safe_vol * cfire::pmath::pow(10.0f, db_delta / 20.0f), 0.0f, 4.0f);
    float final_pitch = std::clamp(safe_pitch * cfire::pmath::pow(2.0f, semi_delta / 12.0f), 0.125f, 4.0f);
    float final_pan = std::clamp(safe_pan, -1.0f, 1.0f);

    {
        std::lock_guard<std::mutex> lock(eng.mtx);
        bool placed = false;
        for (auto& v : eng.voices) {
            if (!v.active) {
                if (v.data != s) {
                    if (v.data) cfire_audio_sound_release(v.data);
                    cfire_audio_sound_retain(s);
                    v.data = s;
                }
                v.cursor_frame = 0.0;
                v.paused = false;
                v.active = true;
                v.use_overrides = true;
                v.gain_override = final_gain;
                v.pitch_override = final_pitch;
                v.pan_override = final_pan;
                placed = true;
                break;
            }
        }
        if (!placed && eng.voices.size() < 64) {
            cfire_audio_sound_retain(s);
            eng.voices.push_back(ActiveVoice{s, 0.0, false, true, true, final_gain, final_pitch, final_pan});
        }
    }
    if (eng.headless.load(std::memory_order_relaxed)) {
        cfire_audio_step_mixer(256);
    }
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    wasm_pump_audio();
#endif
}

void cfire_audio_sound_stop(cfire_audio_sound_t s) {
    if (!s) return;
    auto& eng = engine();
    std::lock_guard<std::mutex> lock(eng.mtx);
    for (auto& v : eng.voices) {
        if (v.data == s) v.active = false;
    }
}

void cfire_audio_sound_pause(cfire_audio_sound_t s) {
    if (!s) return;
    auto& eng = engine();
    std::lock_guard<std::mutex> lock(eng.mtx);
    for (auto& v : eng.voices) {
        if (v.data == s && v.active) v.paused = true;
    }
}

void cfire_audio_sound_resume(cfire_audio_sound_t s) {
    if (!s) return;
    wake_if_idle_suspended();
    auto& eng = engine();
    std::lock_guard<std::mutex> lock(eng.mtx);
    for (auto& v : eng.voices) {
        if (v.data == s && v.active) v.paused = false;
    }
}

bool cfire_audio_sound_is_playing(cfire_audio_sound_t s) {
    if (!s) return false;
    auto& eng = engine();
    std::lock_guard<std::mutex> lock(eng.mtx);
    for (const auto& v : eng.voices) {
        if (v.data == s && v.active && !v.paused) return true;
    }
    return false;
}

void cfire_audio_sound_set_volume(cfire_audio_sound_t s, float vol) {
    if (s) s->volume.store(std::clamp(vol, 0.0f, 2.0f), std::memory_order_relaxed);
}

void cfire_audio_sound_set_pitch(cfire_audio_sound_t s, float pitch) {
    if (s) s->pitch.store(std::clamp(pitch, 0.125f, 4.0f), std::memory_order_relaxed);
}

void cfire_audio_sound_set_pan(cfire_audio_sound_t s, float pan) {
    if (s) s->pan.store(std::clamp(pan, -1.0f, 1.0f), std::memory_order_relaxed);
}

void cfire_audio_sound_set_looping(cfire_audio_sound_t s, bool loop) {
    if (s) s->looping.store(loop, std::memory_order_relaxed);
}

cfire_status_t cfire_audio_open_stream(
    int32_t sample_rate, int32_t channels, cfire_audio_stream_t* out_stream, cfire_error* out_err
) {
    if (!out_stream) return 1;
    *out_stream = nullptr;
    auto& eng = engine();
    if (!eng.ready.load(std::memory_order_relaxed)) {
        if (cfire_audio_init(sample_rate, channels, out_err) != CFIRE_OK) {
            return 1;
        }
    }
    auto* st = new cfire_audio_stream_s(sample_rate, channels);
    cfire_audio_stream_retain(st);
    {
        std::lock_guard<std::mutex> lock(eng.mtx);
        eng.streams.push_back(st);
    }
    *out_stream = st;
    return CFIRE_OK;
}

void cfire_audio_stream_retain(cfire_audio_stream_t st) {
    if (st) st->refs.fetch_add(1, std::memory_order_relaxed);
}

void cfire_audio_stream_release(cfire_audio_stream_t st) {
    if (st && st->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        delete st;
    }
}

void cfire_audio_stream_push_samples(cfire_audio_stream_t st, const float* samples, size_t count) {
    if (!st || !samples || count == 0) return;
    wake_if_idle_suspended();
    st->push_interleaved(std::span<const float>(samples, count));
    auto& eng = engine();
    if (eng.headless.load(std::memory_order_relaxed)) {
        eng.master_rms.store(st->rms.load(std::memory_order_relaxed), std::memory_order_relaxed);
        eng.master_peak.store(st->peak.load(std::memory_order_relaxed), std::memory_order_relaxed);
    }
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    wasm_pump_audio();
#endif
}

int32_t cfire_audio_stream_queued_frames(cfire_audio_stream_t st) {
    return st ? st->queued_frames() : 0;
}

float cfire_audio_stream_rms_level(cfire_audio_stream_t st) {
    return st ? st->rms.load(std::memory_order_relaxed) : 0.0f;
}

float cfire_audio_stream_peak_level(cfire_audio_stream_t st) {
    return st ? st->peak.load(std::memory_order_relaxed) : 0.0f;
}

void cfire_audio_stream_set_volume(cfire_audio_stream_t st, float vol) {
    if (st) st->volume.store(std::clamp(vol, 0.0f, 2.0f), std::memory_order_relaxed);
}

void cfire_audio_stream_play(cfire_audio_stream_t st) {
    wake_if_idle_suspended();
    if (st) st->playing.store(true, std::memory_order_relaxed);
}

void cfire_audio_stream_pause(cfire_audio_stream_t st) {
    if (st) st->playing.store(false, std::memory_order_relaxed);
}

void cfire_audio_stream_stop(cfire_audio_stream_t st) {
    if (st) {
        st->playing.store(false, std::memory_order_relaxed);
        st->clear();
    }
}

void cfire_audio_stream_close(cfire_audio_stream_t st) {
    if (st) {
        st->closed.store(true, std::memory_order_relaxed);
        st->clear();
    }
}

bool cfire_audio_stream_is_playing(cfire_audio_stream_t st) {
    if (!st) return false;
    return st->playing.load(std::memory_order_relaxed) && !st->closed.load(std::memory_order_relaxed);
}

} // extern "C"
