#pragma once
// runtime/core/audio.hpp — Thin C++23 Wrapper for ext:audio (libcfire_audio.a)

#include "../cfire_prelude.hpp"
#include "../abi/cfire_audio_abi.h"
#include "../abi/cfire_abi_cpp.hpp"
#include "fs.hpp"

#include <cstdint>
#include <cstring>
#include <expected>
#include <filesystem>
#include <span>
#include <utility>
#include <vector>

namespace cfire::audio {

enum class SessionMode : std::int32_t {
    Ambient = 0,
    Playback = 1,
    Solo = 2
};

enum class Waveform : std::int32_t {
    Sine = 0,
    Square = 1,
    Saw = 2,
    Triangle = 3,
    Noise = 4
};

enum class SfxPreset : std::int32_t {
    Tap = 0,
    Coin = 1,
    Laser = 2,
    Explosion = 3,
    PowerUp = 4,
    Jump = 5,
    Alert = 6
};

struct Wave {
    std::vector<float> samples{};
    std::int32_t sample_rate = 48000;
    std::int32_t channels = 2;

    [[nodiscard]] auto frame_count() const noexcept -> std::int32_t {
        if (channels <= 0) return 0;
        return static_cast<std::int32_t>(samples.size() / static_cast<std::size_t>(channels));
    }

    [[nodiscard]] auto duration_sec() const noexcept -> float {
        if (sample_rate <= 0 || channels <= 0) return 0.0f;
        return static_cast<float>(frame_count()) / static_cast<float>(sample_rate);
    }

    void apply_adsr(float attack_sec, float decay_sec, float sustain_level, float release_sec) noexcept {
        cfire_audio_wave_apply_adsr(
            samples.data(), samples.size(), sample_rate, channels,
            attack_sec, decay_sec, sustain_level, release_sec);
    }

    void mix_tone_burst(
        float start_sec,
        float duration_sec,
        float start_hz,
        float end_hz,
        float amp,
        float decay_rate = 8.0f,
        Waveform kind = Waveform::Sine
    ) noexcept {
        cfire_audio_wave_mix_tone_burst(
            samples.data(), samples.size(), sample_rate, channels,
            start_sec, duration_sec, start_hz, end_hz, amp, decay_rate, static_cast<int32_t>(kind));
    }

    void mix_noise_burst(
        float start_sec,
        float duration_sec,
        float amp,
        float decay_rate = 12.0f,
        std::uint32_t seed = 0x51A7F00Du
    ) noexcept {
        cfire_audio_wave_mix_noise_burst(
            samples.data(), samples.size(), sample_rate, channels,
            start_sec, duration_sec, amp, decay_rate, seed);
    }

    void clamp_samples(float limit = 0.98f) noexcept {
        cfire_audio_wave_clamp_samples(samples.data(), samples.size(), limit);
    }
};

namespace detail {

[[nodiscard]] inline auto unpack_wave(cfire_audio_wave_buf& wb) -> Wave {
    Wave w;
    w.sample_rate = wb.sample_rate;
    w.channels = wb.channels;
    if (wb.pcm_f32.ptr && wb.pcm_f32.len > 0) {
        std::size_t count = wb.pcm_f32.len / sizeof(float);
        w.samples.resize(count);
        std::memcpy(w.samples.data(), wb.pcm_f32.ptr, count * sizeof(float));
    }
    cfire_owned_bytes_free(&wb.pcm_f32);
    return w;
}

} // namespace detail

[[nodiscard]] inline auto init(std::int32_t sample_rate = 48000, std::int32_t channels = 2)
    -> std::expected<void, cfire::Error>
{
    cfire_error err{};
    if (cfire_audio_init(sample_rate, channels, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return {};
}

inline void close() noexcept {
    cfire_audio_close();
}

[[nodiscard]] inline auto is_ready() noexcept -> bool {
    return cfire_audio_is_ready();
}

[[nodiscard]] inline auto has_hardware_output() noexcept -> bool {
    return cfire_audio_has_hardware_output();
}

inline void set_session_mode(SessionMode mode) noexcept {
    cfire_audio_set_session_mode(static_cast<int32_t>(mode));
}

inline void set_idle_suspend_ms(std::int64_t ms) noexcept {
    cfire_audio_set_idle_suspend_ms(ms);
}

inline void set_master_volume(float vol) noexcept {
    cfire_audio_set_master_volume(vol);
}

[[nodiscard]] inline auto master_volume() noexcept -> float {
    return cfire_audio_master_volume();
}

inline void step_mixer(std::int32_t frames = 256) noexcept {
    cfire_audio_step_mixer(frames);
}

[[nodiscard]] inline auto rms_level() noexcept -> float {
    return cfire_audio_rms_level();
}

[[nodiscard]] inline auto peak_level() noexcept -> float {
    return cfire_audio_peak_level();
}

[[nodiscard]] inline auto create_wave(
    float duration_sec,
    std::int32_t sample_rate = 48000,
    std::int32_t channels = 2
) -> Wave {
    cfire_audio_wave_buf wb = cfire_audio_create_wave(duration_sec, sample_rate, channels);
    return detail::unpack_wave(wb);
}

[[nodiscard]] inline auto gen_tone(
    Waveform kind,
    float freq_hz,
    float duration_sec,
    float volume = 0.5f,
    std::int32_t sample_rate = 48000
) -> Wave {
    cfire_audio_wave_buf wb = cfire_audio_gen_tone(
        static_cast<int32_t>(kind), freq_hz, duration_sec, volume, sample_rate);
    return detail::unpack_wave(wb);
}

[[nodiscard]] inline auto gen_chirp(
    float start_hz,
    float end_hz,
    float duration_sec,
    Waveform kind = Waveform::Sine,
    float volume = 0.5f,
    std::int32_t sample_rate = 48000
) -> Wave {
    cfire_audio_wave_buf wb = cfire_audio_gen_chirp(
        start_hz, end_hz, duration_sec, static_cast<int32_t>(kind), volume, sample_rate);
    return detail::unpack_wave(wb);
}

[[nodiscard]] inline auto gen_sfx(SfxPreset preset, std::int32_t sample_rate = 48000) -> Wave {
    cfire_audio_wave_buf wb = cfire_audio_gen_sfx(static_cast<int32_t>(preset), sample_rate);
    return detail::unpack_wave(wb);
}

[[nodiscard]] inline auto encode_wav(const Wave& wave) -> std::vector<std::uint8_t> {
    return cfire::abi::take_bytes(
        cfire_audio_encode_wav(wave.samples.data(), wave.samples.size(), wave.sample_rate, wave.channels));
}

[[nodiscard]] inline auto decode_wav(std::span<const std::uint8_t> data)
    -> std::expected<Wave, cfire::Error>
{
    cfire_audio_wave_buf wb{};
    cfire_error err{};
    if (cfire_audio_decode_wav(cfire::abi::bytes_view(data), &wb, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return detail::unpack_wave(wb);
}

[[nodiscard]] inline auto save_wav(const Wave& wave, const std::filesystem::path& path)
    -> std::expected<void, cfire::Error>
{
    auto bytes = encode_wav(wave);
    return cfire::fs::write_bytes(path, bytes);
}

[[nodiscard]] inline auto load_wav(const std::filesystem::path& path)
    -> std::expected<Wave, cfire::Error>
{
    auto bytes = cfire::fs::read_bytes(path);
    if (!bytes) return std::unexpected(bytes.error());
    return decode_wav(*bytes);
}

struct Sound {
    struct Handle {
        cfire_audio_sound_t ptr = nullptr;
        Handle() = default;
        explicit Handle(cfire_audio_sound_t p) noexcept : ptr(p) {}
        ~Handle() { if (ptr) cfire_audio_sound_release(ptr); }
        Handle(const Handle& o) noexcept : ptr(o.ptr) { if (ptr) cfire_audio_sound_retain(ptr); }
        auto operator=(const Handle& o) noexcept -> Handle& {
            if (this != &o) {
                if (o.ptr) cfire_audio_sound_retain(o.ptr);
                if (ptr) cfire_audio_sound_release(ptr);
                ptr = o.ptr;
            }
            return *this;
        }
        Handle(Handle&& o) noexcept : ptr(std::exchange(o.ptr, nullptr)) {}
        auto operator=(Handle&& o) noexcept -> Handle& {
            if (this != &o) {
                if (ptr) cfire_audio_sound_release(ptr);
                ptr = std::exchange(o.ptr, nullptr);
            }
            return *this;
        }
        explicit operator bool() const noexcept { return ptr != nullptr; }
    };

    Handle handle{};

    void play() const noexcept { cfire_audio_sound_play(handle.ptr); }
    void stop() const noexcept { cfire_audio_sound_stop(handle.ptr); }
    void pause() const noexcept { cfire_audio_sound_pause(handle.ptr); }
    void resume() const noexcept { cfire_audio_sound_resume(handle.ptr); }
    [[nodiscard]] auto is_playing() const noexcept -> bool { return cfire_audio_sound_is_playing(handle.ptr); }
    void set_volume(float vol) const noexcept { cfire_audio_sound_set_volume(handle.ptr, vol); }
    void set_pitch(float pitch) const noexcept { cfire_audio_sound_set_pitch(handle.ptr, pitch); }
    void set_pan(float pan) const noexcept { cfire_audio_sound_set_pan(handle.ptr, pan); }
    void set_looping(bool loop) const noexcept { cfire_audio_sound_set_looping(handle.ptr, loop); }
};

[[nodiscard]] inline auto load_sound_from_wave(const Wave& wave) -> Sound {
    return Sound{Sound::Handle(cfire_audio_sound_from_wave(
        wave.samples.data(), wave.samples.size(), wave.sample_rate, wave.channels))};
}

[[nodiscard]] inline auto load_sound(const std::filesystem::path& path)
    -> std::expected<Sound, cfire::Error>
{
    auto w = load_wav(path);
    if (!w) return std::unexpected(w.error());
    return load_sound_from_wave(*w);
}

struct Stream {
    struct Handle {
        cfire_audio_stream_t ptr = nullptr;
        Handle() = default;
        explicit Handle(cfire_audio_stream_t p) noexcept : ptr(p) {}
        ~Handle() { if (ptr) cfire_audio_stream_release(ptr); }
        Handle(const Handle& o) noexcept : ptr(o.ptr) { if (ptr) cfire_audio_stream_retain(ptr); }
        auto operator=(const Handle& o) noexcept -> Handle& {
            if (this != &o) {
                if (o.ptr) cfire_audio_stream_retain(o.ptr);
                if (ptr) cfire_audio_stream_release(ptr);
                ptr = o.ptr;
            }
            return *this;
        }
        Handle(Handle&& o) noexcept : ptr(std::exchange(o.ptr, nullptr)) {}
        auto operator=(Handle&& o) noexcept -> Handle& {
            if (this != &o) {
                if (ptr) cfire_audio_stream_release(ptr);
                ptr = std::exchange(o.ptr, nullptr);
            }
            return *this;
        }
        explicit operator bool() const noexcept { return ptr != nullptr; }
    };

    Handle handle{};

    void push_samples(std::span<const float> samples) const noexcept {
        cfire_audio_stream_push_samples(handle.ptr, samples.data(), samples.size());
    }
    [[nodiscard]] auto queued_frames() const noexcept -> std::int32_t {
        return cfire_audio_stream_queued_frames(handle.ptr);
    }
    [[nodiscard]] auto needs_data(std::int32_t target_frames = 2048) const noexcept -> bool {
        return queued_frames() < target_frames;
    }
    [[nodiscard]] auto rms_level() const noexcept -> float {
        return cfire_audio_stream_rms_level(handle.ptr);
    }
    [[nodiscard]] auto peak_level() const noexcept -> float {
        return cfire_audio_stream_peak_level(handle.ptr);
    }
    void set_volume(float vol) const noexcept { cfire_audio_stream_set_volume(handle.ptr, vol); }
    void play() const noexcept { cfire_audio_stream_play(handle.ptr); }
    void pause() const noexcept { cfire_audio_stream_pause(handle.ptr); }
    void stop() const noexcept { cfire_audio_stream_stop(handle.ptr); }
    void close() const noexcept { cfire_audio_stream_close(handle.ptr); }
};

[[nodiscard]] inline auto open_stream(std::int32_t sample_rate = 48000, std::int32_t channels = 2)
    -> std::expected<Stream, cfire::Error>
{
    cfire_audio_stream_t st = nullptr;
    cfire_error err{};
    if (cfire_audio_open_stream(sample_rate, channels, &st, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return Stream{Stream::Handle(st)};
}

} // namespace cfire::audio
