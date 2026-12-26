/*
 * SPDX-FileCopyrightText: 2026 MasterStupid
 * SPDX-License-Identifier: Apache-2.0
 *
 * Host-testable DSP, WAV/MP3 decoding, ID3 tag extraction, and BH1098G AT parsing
 * for the Metalio E-Ink 4 Plus (ESP32-S31) audio pipeline.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#define METALIO_AUDIO_OUT_RATE 16000u
#define METALIO_BT_ADDR_LEN 12u
#define METALIO_BT_NAME_MAX 64u
#define METALIO_BT_MAX_DEVICES 16u

typedef struct {
    char addr[METALIO_BT_ADDR_LEN + 1];
    char name[METALIO_BT_NAME_MAX];
} metalio_bt_device_t;

typedef struct {
    uint32_t sample_rate;
    uint16_t channels;
    uint16_t bits_per_sample;
    uint32_t data_offset;
    uint32_t data_bytes;
    uint32_t duration_ms;
} metalio_wav_info_t;

typedef struct {
    uint32_t src_rate;
    uint32_t dst_rate;
    uint64_t frac_q16;
    int16_t prev_sample;
    bool have_prev;
} metalio_resampler_t;

typedef struct metalio_decoder_s metalio_decoder_t;

/* Quadratic perceptual volume curve (0..100%) scaled into a 32-bit Philips I2S slot. */
int32_t metalio_pcm_scale_slot32(int16_t sample, uint8_t volume_pct);

/* Initialize linear resampler from src_rate to dst_rate (default 16000 Hz for BH1098G). */
void metalio_resampler_init(metalio_resampler_t *rs, uint32_t src_rate, uint32_t dst_rate);

/* Resample interleaved mono/stereo int16 PCM into stereo 32-bit I2S slots (L=R=mono).
 * Returns number of output stereo frames written (each frame is 2 x int32_t = 8 bytes). */
size_t metalio_resampler_process_i2s32(metalio_resampler_t *rs,
                                       const int16_t *in_pcm, size_t in_frames,
                                       uint16_t in_channels, uint8_t volume_pct,
                                       int32_t *out_slots, size_t max_out_frames,
                                       size_t *consumed_in_frames);

/* Parse RIFF/WAVE header from FILE*; returns true on valid 8/16-bit PCM WAV. */
bool metalio_wav_parse(FILE *fp, metalio_wav_info_t *info);

/* Extract UTF-8 (NFC-normalized Vietnamese) title & artist from MP3 ID3v2/ID3v1 tags. */
void metalio_id3_extract(FILE *fp, char *title, size_t title_cap,
                         char *artist, size_t artist_cap);

/* Parse BH1098G discovery line "AT+BT:<12hex><name>" into device struct. */
bool metalio_bh_parse_bt_line(const char *line, metalio_bt_device_t *out);

/* Return true if path has a supported .mp3 or .wav extension (case-insensitive). */
bool metalio_audio_is_supported_ext(const char *path);

/* Unified streaming audio decoder (MP3 via dr_mp3 or PCM WAV).
 * Memory allocator callbacks default to malloc/realloc/free when NULL (firmware passes PSRAM). */
typedef void *(*metalio_alloc_fn)(size_t bytes);
typedef void *(*metalio_realloc_fn)(void *ptr, size_t bytes);
typedef void (*metalio_free_fn)(void *ptr);

metalio_decoder_t *metalio_decoder_open(const char *path,
                                        metalio_alloc_fn alloc_fn,
                                        metalio_realloc_fn realloc_fn,
                                        metalio_free_fn free_fn);
void metalio_decoder_close(metalio_decoder_t *dec);
uint32_t metalio_decoder_sample_rate(const metalio_decoder_t *dec);
uint16_t metalio_decoder_channels(const metalio_decoder_t *dec);
uint32_t metalio_decoder_duration_ms(const metalio_decoder_t *dec);
uint32_t metalio_decoder_position_ms(const metalio_decoder_t *dec);
bool metalio_decoder_is_mp3(const metalio_decoder_t *dec);
const char *metalio_decoder_title(const metalio_decoder_t *dec);
const char *metalio_decoder_artist(const metalio_decoder_t *dec);
bool metalio_decoder_seek_ms(metalio_decoder_t *dec, uint32_t target_ms);
/* Read up to max_frames interleaved int16 frames; returns 0 at EOF, <0 on read error. */
int metalio_decoder_read_s16(metalio_decoder_t *dec, int16_t *out, size_t max_frames);

#ifdef __cplusplus
}
#endif
