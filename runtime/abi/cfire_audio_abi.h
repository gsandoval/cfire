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
typedef struct cfire_audio_polysynth_s* cfire_audio_polysynth_t;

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
int64_t cfire_audio_monotonic_ms(void);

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
);
void cfire_audio_wave_clamp_samples(float* samples, size_t sample_count, float limit);
void cfire_audio_wave_reverse(float* samples, size_t sample_count, int32_t channels);
void cfire_audio_wave_metrics(
    const float* samples,
    size_t sample_count,
    float* out_peak_db,
    float* out_rms_db
);

// Studio DSP kernels (in-place fixed length)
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
);
void cfire_audio_wave_saturate(float* samples, size_t sample_count, float drive);
void cfire_audio_wave_normalize(float* samples, size_t sample_count, float target_db, float ceiling);
void cfire_audio_wave_gain(float* samples, size_t sample_count, float gain_mul);
void cfire_audio_wave_fade(
    float* samples,
    size_t sample_count,
    int32_t sample_rate,
    int32_t channels,
    float fade_in_sec,
    float fade_out_sec
);
void cfire_audio_wave_pan_widen(
    float* samples,
    size_t sample_count,
    int32_t sample_rate,
    int32_t channels,
    float pan,
    float width
);
void cfire_audio_wave_chorus(
    float* samples,
    size_t sample_count,
    int32_t sample_rate,
    int32_t channels,
    float depth_ms,
    float rate_hz,
    float wet
);

// Studio DSP kernels (resizing / tail-producing)
void cfire_audio_wave_trim_silence_out(
    const float* samples,
    size_t sample_count,
    int32_t channels,
    float threshold_db,
    cfire_owned_bytes* out_pcm
);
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
);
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
);
float cfire_audio_powf(float base, float exp);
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
);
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
);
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
);
void cfire_audio_wave_slice_out(
    const float* samples,
    size_t sample_count,
    int32_t sample_rate,
    int32_t channels,
    float start_sec,
    float end_sec,
    cfire_owned_bytes* out_pcm
);
void cfire_audio_wave_pitch_shift_out(
    const float* samples,
    size_t sample_count,
    int32_t sample_rate,
    int32_t channels,
    float semitones,
    cfire_owned_bytes* out_pcm
);
void cfire_audio_wave_wrap_loop_out(
    const float* samples,
    size_t sample_count,
    int32_t sample_rate,
    int32_t channels,
    float loop_sec,
    cfire_owned_bytes* out_pcm
);

// Acoustic instrument synth kernels (stereo interleaved f32 PCM)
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
);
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
);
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
);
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
);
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
);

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
void cfire_audio_sound_play_ex(
    cfire_audio_sound_t s,
    float volume,
    float pitch,
    float pan,
    float pitch_jitter_semis,
    float gain_jitter_db,
    uint32_t seed
);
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
bool cfire_audio_stream_is_playing(cfire_audio_stream_t st);

// Real-time polyphonic synth engine
cfire_audio_polysynth_t cfire_audio_polysynth_create(int32_t sample_rate, int32_t max_voices);
void cfire_audio_polysynth_release(cfire_audio_polysynth_t ps);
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
);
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
);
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
);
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
);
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
);
void cfire_audio_polysynth_set_pitch_bend(cfire_audio_polysynth_t ps, float semitones);
void cfire_audio_polysynth_set_sustain_pedal(cfire_audio_polysynth_t ps, bool down);
void cfire_audio_polysynth_set_volume(cfire_audio_polysynth_t ps, float volume);
void cfire_audio_polysynth_set_reverb(
    cfire_audio_polysynth_t ps,
    float room,
    float damp,
    float predelay_ms,
    float width,
    float wet
);
void cfire_audio_polysynth_note_on(cfire_audio_polysynth_t ps, int32_t voice_id, float hz, float velocity);
void cfire_audio_polysynth_note_off(cfire_audio_polysynth_t ps, int32_t voice_id);
void cfire_audio_polysynth_all_notes_off(cfire_audio_polysynth_t ps);
int32_t cfire_audio_polysynth_active_voices(cfire_audio_polysynth_t ps);
void cfire_audio_polysynth_render_block_out(cfire_audio_polysynth_t ps, int32_t frames, cfire_owned_bytes* out_pcm);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_AUDIO_ABI_H
