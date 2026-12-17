#pragma once
// runtime/abi/cfire_audio_abi.h — C11/C++23 ABI for ext:audio (libcfire_audio.a)

#ifndef CFIRE_AUDIO_ABI_H
#define CFIRE_AUDIO_ABI_H

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cfire_audio_sound_s* cfire_audio_sound_t;
typedef struct cfire_audio_stream_s* cfire_audio_stream_t;

typedef struct cfire_audio_wave_buf {
    cfire_owned_bytes pcm_f32;
    int32_t sample_rate;
    int32_t channels;
} cfire_audio_wave_buf;

// Device lifecycle & metering
cfire_status_t cfire_audio_init(int32_t sample_rate, int32_t channels, cfire_error* out_err);
void cfire_audio_close(void);
bool cfire_audio_is_ready(void);
bool cfire_audio_has_hardware_output(void);
void cfire_audio_set_session_mode(int32_t mode);
void cfire_audio_set_idle_suspend_ms(int64_t ms);
void cfire_audio_set_master_volume(float vol);
float cfire_audio_master_volume(void);
void cfire_audio_step_mixer(int32_t frames);
float cfire_audio_rms_level(void);
float cfire_audio_peak_level(void);

// Wave mutators & procedural synthesis
void cfire_audio_wave_apply_adsr(
    float* samples,
    size_t sample_count,
    int32_t sample_rate,
    int32_t channels,
    float attack_sec,
    float decay_sec,
    float sustain_level,
    float release_sec
);
void cfire_audio_wave_mix_tone_burst(
    float* samples,
    size_t sample_count,
    int32_t sample_rate,
    int32_t channels,
    float start_sec,
    float duration_sec,
    float start_hz,
    float end_hz,
    float amp,
    float decay_rate,
    int32_t kind
);
void cfire_audio_wave_mix_noise_burst(
    float* samples,
    size_t sample_count,
    int32_t sample_rate,
    int32_t channels,
    float start_sec,
    float duration_sec,
    float amp,
    float decay_rate,
    uint32_t seed
);
void cfire_audio_wave_clamp_samples(float* samples, size_t sample_count, float limit);

cfire_audio_wave_buf cfire_audio_create_wave(float duration_sec, int32_t sample_rate, int32_t channels);
cfire_audio_wave_buf cfire_audio_gen_tone(
    int32_t kind,
    float freq_hz,
    float duration_sec,
    float volume,
    int32_t sample_rate
);
cfire_audio_wave_buf cfire_audio_gen_chirp(
    float start_hz,
    float end_hz,
    float duration_sec,
    int32_t kind,
    float volume,
    int32_t sample_rate
);
cfire_audio_wave_buf cfire_audio_gen_sfx(int32_t preset, int32_t sample_rate);

cfire_owned_bytes cfire_audio_encode_wav(
    const float* samples,
    size_t sample_count,
    int32_t sample_rate,
    int32_t channels
);
cfire_status_t cfire_audio_decode_wav(
    cfire_bytes_view data,
    cfire_audio_wave_buf* out_wave,
    cfire_error* out_err
);
void cfire_audio_create_wave_out(float duration_sec, int32_t sample_rate, int32_t channels, cfire_owned_bytes* out_pcm, int32_t* out_sr, int32_t* out_ch);
void cfire_audio_gen_tone_out(int32_t kind, float freq_hz, float duration_sec, float volume, int32_t sample_rate, cfire_owned_bytes* out_pcm, int32_t* out_sr, int32_t* out_ch);
void cfire_audio_gen_chirp_out(float start_hz, float end_hz, float duration_sec, int32_t kind, float volume, int32_t sample_rate, cfire_owned_bytes* out_pcm, int32_t* out_sr, int32_t* out_ch);
void cfire_audio_gen_sfx_out(int32_t preset, int32_t sample_rate, cfire_owned_bytes* out_pcm, int32_t* out_sr, int32_t* out_ch);
cfire_status_t cfire_audio_decode_wav_out(cfire_bytes_view data, cfire_owned_bytes* out_pcm, int32_t* out_sr, int32_t* out_ch, cfire_error* out_err);

// Sound handles
cfire_audio_sound_t cfire_audio_sound_from_wave(
    const float* samples,
    size_t sample_count,
    int32_t sample_rate,
    int32_t channels
);
void cfire_audio_sound_retain(cfire_audio_sound_t s);
void cfire_audio_sound_release(cfire_audio_sound_t s);
void cfire_audio_sound_play(cfire_audio_sound_t s);
void cfire_audio_sound_stop(cfire_audio_sound_t s);
void cfire_audio_sound_pause(cfire_audio_sound_t s);
void cfire_audio_sound_resume(cfire_audio_sound_t s);
bool cfire_audio_sound_is_playing(cfire_audio_sound_t s);
void cfire_audio_sound_set_volume(cfire_audio_sound_t s, float vol);
void cfire_audio_sound_set_pitch(cfire_audio_sound_t s, float pitch);
void cfire_audio_sound_set_pan(cfire_audio_sound_t s, float pan);
void cfire_audio_sound_set_looping(cfire_audio_sound_t s, bool loop);

// Stream handles
cfire_status_t cfire_audio_open_stream(
    int32_t sample_rate,
    int32_t channels,
    cfire_audio_stream_t* out_stream,
    cfire_error* out_err
);
void cfire_audio_stream_retain(cfire_audio_stream_t st);
void cfire_audio_stream_release(cfire_audio_stream_t st);
void cfire_audio_stream_push_samples(cfire_audio_stream_t st, const float* samples, size_t count);
int32_t cfire_audio_stream_queued_frames(cfire_audio_stream_t st);
float cfire_audio_stream_rms_level(cfire_audio_stream_t st);
float cfire_audio_stream_peak_level(cfire_audio_stream_t st);
void cfire_audio_stream_set_volume(cfire_audio_stream_t st, float vol);
void cfire_audio_stream_play(cfire_audio_stream_t st);
void cfire_audio_stream_pause(cfire_audio_stream_t st);
void cfire_audio_stream_stop(cfire_audio_stream_t st);
void cfire_audio_stream_close(cfire_audio_stream_t st);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_AUDIO_ABI_H
