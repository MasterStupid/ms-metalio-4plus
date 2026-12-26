/*
 * SPDX-FileCopyrightText: 2026 MasterStupid
 * SPDX-License-Identifier: Apache-2.0
 *
 * Host-testable audio DSP, WAV/MP3 streaming decoder, ID3v2/ID3v1 UTF-8/UTF-16 tag
 * extraction (with Vietnamese NFC normalization), and BH1098G AT line parser.
 */
#include "metalio_audio_core.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define DR_MP3_NO_STDIO
#define DR_MP3_IMPLEMENTATION
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#if !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
#endif
#include "third_party/dr_mp3.h"
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

struct metalio_decoder_s {
    FILE *fp;
    bool is_mp3;
    uint32_t sample_rate;
    uint16_t channels;
    uint32_t duration_ms;
    uint64_t played_frames;
    metalio_wav_info_t wav;
    uint32_t wav_bytes_read;
    drmp3 mp3;
    bool mp3_ready;
    metalio_alloc_fn alloc_fn;
    metalio_realloc_fn realloc_fn;
    metalio_free_fn free_fn;
    char title[96];
    char artist[64];
};

static uint16_t rd_le16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t rd_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t rd_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint32_t rd_syncsafe32(const uint8_t *p) {
    return (((uint32_t)(p[0] & 0x7Fu)) << 21) |
           (((uint32_t)(p[1] & 0x7Fu)) << 14) |
           (((uint32_t)(p[2] & 0x7Fu)) << 7) |
           ((uint32_t)(p[3] & 0x7Fu));
}

int32_t metalio_pcm_scale_slot32(int16_t sample, uint8_t volume_pct) {
    uint32_t v = volume_pct > 100u ? 100u : volume_pct;
    int32_t gain_q16 = (int32_t)((v * v * 65536u) / 10000u);
    int64_t scaled = (int64_t)sample * (int64_t)gain_q16;
    if (scaled > INT32_MAX) scaled = INT32_MAX;
    if (scaled < INT32_MIN) scaled = INT32_MIN;
    return (int32_t)scaled;
}

void metalio_resampler_init(metalio_resampler_t *rs, uint32_t src_rate, uint32_t dst_rate) {
    if (!rs) return;
    rs->src_rate = src_rate ? src_rate : METALIO_AUDIO_OUT_RATE;
    rs->dst_rate = dst_rate ? dst_rate : METALIO_AUDIO_OUT_RATE;
    rs->frac_q16 = 0;
    rs->prev_sample = 0;
    rs->have_prev = false;
}

static inline int16_t mono_sample_at(const int16_t *pcm, size_t idx, uint16_t channels) {
    if (channels <= 1u) return pcm[idx];
    int32_t sum = (int32_t)pcm[idx * channels] + (int32_t)pcm[idx * channels + 1u];
    return (int16_t)(sum / 2);
}

size_t metalio_resampler_process_i2s32(metalio_resampler_t *rs,
                                       const int16_t *in_pcm, size_t in_frames,
                                       uint16_t in_channels, uint8_t volume_pct,
                                       int32_t *out_slots, size_t max_out_frames,
                                       size_t *consumed_in_frames) {
    if (consumed_in_frames) *consumed_in_frames = 0;
    if (!rs || !in_pcm || !out_slots || !in_frames || !max_out_frames) return 0;
    if (in_channels == 0) in_channels = 1;

    /* Fast 1:1 path when source already matches output clock (e.g. 16 kHz). */
    if (rs->src_rate == rs->dst_rate) {
        size_t count = in_frames < max_out_frames ? in_frames : max_out_frames;
        for (size_t i = 0; i < count; ++i) {
            int16_t m = mono_sample_at(in_pcm, i, in_channels);
            int32_t s32 = metalio_pcm_scale_slot32(m, volume_pct);
            out_slots[i * 2u] = s32;
            out_slots[i * 2u + 1u] = s32;
        }
        rs->prev_sample = mono_sample_at(in_pcm, count - 1u, in_channels);
        rs->have_prev = true;
        if (consumed_in_frames) *consumed_in_frames = count;
        return count;
    }

    /* Stateful Q16.16 linear interpolation across chunk boundaries. */
    uint64_t step_q16 = ((uint64_t)rs->src_rate << 16) / (uint64_t)rs->dst_rate;
    if (step_q16 == 0) step_q16 = 1;

    size_t out_n = 0;
    uint64_t pos_q16 = rs->frac_q16;
    uint64_t limit_q16 = ((uint64_t)in_frames) << 16;

    while (out_n < max_out_frames && pos_q16 < limit_q16) {
        size_t idx = (size_t)(pos_q16 >> 16);
        uint32_t frac = (uint32_t)(pos_q16 & 0xFFFFu);
        int16_t s0 = (idx == 0 && rs->have_prev) ? rs->prev_sample : mono_sample_at(in_pcm, idx == 0 ? 0 : idx - 1u, in_channels);
        int16_t s1 = mono_sample_at(in_pcm, idx, in_channels);
        int32_t interp = (int32_t)s0 + (int32_t)(((int64_t)(s1 - s0) * (int64_t)frac) >> 16);
        if (interp > 32767) interp = 32767;
        if (interp < -32768) interp = -32768;
        int32_t s32 = metalio_pcm_scale_slot32((int16_t)interp, volume_pct);
        out_slots[out_n * 2u] = s32;
        out_slots[out_n * 2u + 1u] = s32;
        ++out_n;
        pos_q16 += step_q16;
    }

    size_t consumed = (size_t)(pos_q16 >> 16);
    if (consumed > in_frames) consumed = in_frames;
    if (consumed > 0) {
        rs->prev_sample = mono_sample_at(in_pcm, consumed - 1u, in_channels);
        rs->have_prev = true;
    }
    rs->frac_q16 = pos_q16 - ((uint64_t)consumed << 16);
    if (consumed_in_frames) *consumed_in_frames = consumed;
    return out_n;
}

bool metalio_wav_parse(FILE *fp, metalio_wav_info_t *info) {
    if (!fp || !info) return false;
    memset(info, 0, sizeof(*info));
    if (fseek(fp, 0, SEEK_SET) != 0) return false;

    uint8_t riff[12];
    if (fread(riff, 1, sizeof(riff), fp) != sizeof(riff)) return false;
    if (memcmp(riff, "RIFF", 4) != 0 || memcmp(riff + 8, "WAVE", 4) != 0) return false;

    bool got_fmt = false, got_data = false;
    for (unsigned chunks = 0; chunks < 64u && !(got_fmt && got_data); ++chunks) {
        uint8_t hdr[8];
        if (fread(hdr, 1, sizeof(hdr), fp) != sizeof(hdr)) break;
        uint32_t sz = rd_le32(hdr + 4);
        long body_pos = ftell(fp);
        if (body_pos < 0) return false;

        if (memcmp(hdr, "fmt ", 4) == 0 && sz >= 16u) {
            uint8_t fmt[16];
            if (fread(fmt, 1, sizeof(fmt), fp) != sizeof(fmt)) return false;
            uint16_t format_tag = rd_le16(fmt + 0);
            uint16_t ch = rd_le16(fmt + 2);
            uint32_t rate = rd_le32(fmt + 4);
            uint16_t bits = rd_le16(fmt + 14);
            if (format_tag != 1u || (ch != 1u && ch != 2u) ||
                (bits != 8u && bits != 16u) || rate < 8000u || rate > 96000u) {
                return false;
            }
            info->channels = ch;
            info->sample_rate = rate;
            info->bits_per_sample = bits;
            got_fmt = true;
        } else if (memcmp(hdr, "data", 4) == 0) {
            info->data_offset = (uint32_t)body_pos;
            info->data_bytes = sz;
            got_data = true;
            break;
        }

        uint32_t skip = sz + (sz & 1u);
        if (fseek(fp, body_pos + (long)skip, SEEK_SET) != 0) break;
    }

    if (!got_fmt || !got_data || !info->data_bytes) return false;
    uint32_t bytes_per_frame = (uint32_t)info->channels * (uint32_t)(info->bits_per_sample / 8u);
    if (!bytes_per_frame) return false;
    uint64_t total_frames = info->data_bytes / bytes_per_frame;
    info->duration_ms = (uint32_t)((total_frames * 1000u) / info->sample_rate);
    return true;
}

static size_t append_utf8_cp(char *out, size_t cap, size_t len, uint32_t cp) {
    if (cp == 0 || len + 1 >= cap) return len;
    if (cp < 0x80u) {
        if (cp >= 0x20u) out[len++] = (char)cp;
    } else if (cp < 0x800u && len + 2 < cap) {
        out[len++] = (char)(0xC0u | (cp >> 6));
        out[len++] = (char)(0x80u | (cp & 0x3Fu));
    } else if (cp < 0x10000u && len + 3 < cap) {
        out[len++] = (char)(0xE0u | (cp >> 12));
        out[len++] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[len++] = (char)(0x80u | (cp & 0x3Fu));
    } else if (cp <= 0x10FFFFu && len + 4 < cap) {
        out[len++] = (char)(0xF0u | (cp >> 18));
        out[len++] = (char)(0x80u | ((cp >> 12) & 0x3Fu));
        out[len++] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[len++] = (char)(0x80u | (cp & 0x3Fu));
    }
    return len;
}

static void trim_inplace(char *s) {
    if (!s || !s[0]) return;
    size_t len = strlen(s);
    while (len > 0 && ((unsigned char)s[len - 1] <= ' ')) s[--len] = '\0';
    size_t start = 0;
    while (s[start] && ((unsigned char)s[start] <= ' ')) ++start;
    if (start > 0) memmove(s, s + start, len - start + 1);
}

static void decode_id3_text(const uint8_t *payload, size_t len, char *out, size_t cap) {
    if (!payload || len < 2 || !out || cap < 2) return;
    uint8_t enc = payload[0];
    const uint8_t *src = payload + 1;
    size_t n = len - 1;
    size_t w = 0;

    if (enc == 0u) {
        /* ISO-8859-1 */
        for (size_t i = 0; i < n && src[i] != 0; ++i) {
            w = append_utf8_cp(out, cap, w, src[i]);
        }
    } else if (enc == 3u) {
        /* UTF-8 */
        for (size_t i = 0; i < n && src[i] != 0 && w + 1 < cap; ++i) {
            if (src[i] >= 0x20u || src[i] >= 0x80u) out[w++] = (char)src[i];
        }
    } else if (enc == 1u || enc == 2u) {
        /* UTF-16 with optional BOM (enc==1) or UTF-16BE (enc==2) */
        bool be = (enc == 2u);
        size_t pos = 0;
        if (enc == 1u && n >= 2u) {
            if (src[0] == 0xFEu && src[1] == 0xFFu) { be = true; pos = 2u; }
            else if (src[0] == 0xFFu && src[1] == 0xFEu) { be = false; pos = 2u; }
        }
        while (pos + 1u < n) {
            uint16_t u = be ? (uint16_t)(((uint16_t)src[pos] << 8) | src[pos + 1u])
                            : (uint16_t)(((uint16_t)src[pos + 1u] << 8) | src[pos]);
            pos += 2u;
            if (u == 0) break;
            if (u >= 0xD800u && u <= 0xDBFFu && pos + 1u < n) {
                uint16_t lo = be ? (uint16_t)(((uint16_t)src[pos] << 8) | src[pos + 1u])
                                 : (uint16_t)(((uint16_t)src[pos + 1u] << 8) | src[pos]);
                if (lo >= 0xDC00u && lo <= 0xDFFFu) {
                    pos += 2u;
                    uint32_t cp = 0x10000u + ((((uint32_t)(u - 0xD800u)) << 10) | (uint32_t)(lo - 0xDC00u));
                    w = append_utf8_cp(out, cap, w, cp);
                    continue;
                }
            }
            w = append_utf8_cp(out, cap, w, u);
        }
    }
    out[w] = '\0';
    trim_inplace(out);
}

void metalio_id3_extract(FILE *fp, char *title, size_t title_cap,
                         char *artist, size_t artist_cap) {
    if (title && title_cap) title[0] = '\0';
    if (artist && artist_cap) artist[0] = '\0';
    if (!fp) return;

    long saved = ftell(fp);
    if (fseek(fp, 0, SEEK_SET) == 0) {
        uint8_t hdr[10];
        if (fread(hdr, 1, sizeof(hdr), fp) == sizeof(hdr) && memcmp(hdr, "ID3", 3) == 0) {
            uint8_t ver = hdr[3];
            uint32_t tag_size = rd_syncsafe32(hdr + 6);
            if ((ver == 3u || ver == 4u) && tag_size > 10u && tag_size < (4u * 1024u * 1024u)) {
                uint32_t read_pos = 0;
                if (hdr[5] & 0x40u) {
                    uint8_t ext[4];
                    if (fread(ext, 1, 4, fp) == 4) {
                        uint32_t ext_sz = (ver == 4u) ? rd_syncsafe32(ext) : rd_be32(ext);
                        if (ext_sz >= 4u && ext_sz < tag_size) {
                            (void)fseek(fp, (long)(ext_sz - 4u), SEEK_CUR);
                            read_pos += ext_sz;
                        }
                    }
                }
                while (read_pos + 10u <= tag_size) {
                    uint8_t fh[10];
                    if (fread(fh, 1, sizeof(fh), fp) != sizeof(fh)) break;
                    read_pos += 10u;
                    if (fh[0] == 0) break;
                    uint32_t fsz = (ver == 4u) ? rd_syncsafe32(fh + 4) : rd_be32(fh + 4);
                    if (fsz == 0 || read_pos + fsz > tag_size) break;
                    bool want_title = title && !title[0] && memcmp(fh, "TIT2", 4) == 0;
                    bool want_artist = artist && !artist[0] && memcmp(fh, "TPE1", 4) == 0;
                    if ((want_title || want_artist) && fsz <= 256u) {
                        uint8_t buf[256];
                        if (fread(buf, 1, fsz, fp) == fsz) {
                            if (want_title) decode_id3_text(buf, fsz, title, title_cap);
                            else decode_id3_text(buf, fsz, artist, artist_cap);
                        }
                    } else {
                        if (fseek(fp, (long)fsz, SEEK_CUR) != 0) break;
                    }
                    read_pos += fsz;
                    if ((!title || title[0]) && (!artist || artist[0])) break;
                }
            }
        }
    }

    /* Fallback to ID3v1 at EOF-128 if title or artist still missing. */
    if (((title && !title[0]) || (artist && !artist[0])) && fseek(fp, -128, SEEK_END) == 0) {
        uint8_t v1[128];
        if (fread(v1, 1, sizeof(v1), fp) == sizeof(v1) && memcmp(v1, "TAG", 3) == 0) {
            if (title && !title[0]) {
                uint8_t tmp[31];
                tmp[0] = 0;
                memcpy(tmp + 1, v1 + 3, 30);
                decode_id3_text(tmp, sizeof(tmp), title, title_cap);
            }
            if (artist && !artist[0]) {
                uint8_t tmp[31];
                tmp[0] = 0;
                memcpy(tmp + 1, v1 + 33, 30);
                decode_id3_text(tmp, sizeof(tmp), artist, artist_cap);
            }
        }
    }

    if (saved >= 0) (void)fseek(fp, saved, SEEK_SET);
}

bool metalio_bh_parse_bt_line(const char *line, metalio_bt_device_t *out) {
    if (!line || !out) return false;
    const char *p = strstr(line, "AT+BT:");
    if (!p) return false;
    p += 6;
    if (strlen(p) < METALIO_BT_ADDR_LEN) return false;
    for (size_t i = 0; i < METALIO_BT_ADDR_LEN; ++i) {
        if (!isxdigit((unsigned char)p[i])) return false;
        out->addr[i] = (char)toupper((unsigned char)p[i]);
    }
    out->addr[METALIO_BT_ADDR_LEN] = '\0';
    const char *name = p + METALIO_BT_ADDR_LEN;
    while (*name == ' ' || *name == ',' || *name == ':') ++name;
    size_t n = 0;
    while (name[n] && name[n] != '\r' && name[n] != '\n' && n + 1 < sizeof(out->name)) {
        out->name[n] = name[n];
        ++n;
    }
    out->name[n] = '\0';
    trim_inplace(out->name);
    if (!out->name[0]) {
        snprintf(out->name, sizeof(out->name), "BT-%s", out->addr + 8);
    }
    return true;
}

bool metalio_audio_is_supported_ext(const char *path) {
    if (!path || !path[0]) return false;
    const char *dot = strrchr(path, '.');
    if (!dot) return false;
    return !strcasecmp(dot, ".mp3") || !strcasecmp(dot, ".wav");
}

static size_t mp3_on_read(void *ud, void *buf, size_t bytes) {
    metalio_decoder_t *dec = (metalio_decoder_t *)ud;
    if (!dec || !dec->fp) return 0;
    return fread(buf, 1, bytes, dec->fp);
}

static drmp3_bool32 mp3_on_seek(void *ud, int offset, drmp3_seek_origin origin) {
    metalio_decoder_t *dec = (metalio_decoder_t *)ud;
    if (!dec || !dec->fp) return DRMP3_FALSE;
    int whence = SEEK_SET;
    if (origin == DRMP3_SEEK_CUR) whence = SEEK_CUR;
    else if (origin == DRMP3_SEEK_END) whence = SEEK_END;
    return fseek(dec->fp, offset, whence) == 0 ? DRMP3_TRUE : DRMP3_FALSE;
}

static drmp3_bool32 mp3_on_tell(void *ud, drmp3_int64 *cursor) {
    metalio_decoder_t *dec = (metalio_decoder_t *)ud;
    if (!dec || !dec->fp || !cursor) return DRMP3_FALSE;
    long pos = ftell(dec->fp);
    if (pos < 0) return DRMP3_FALSE;
    *cursor = (drmp3_int64)pos;
    return DRMP3_TRUE;
}

static void *mp3_alloc_cb(size_t sz, void *ud) {
    metalio_decoder_t *dec = (metalio_decoder_t *)ud;
    return dec && dec->alloc_fn ? dec->alloc_fn(sz) : malloc(sz);
}

static void *mp3_realloc_cb(void *p, size_t sz, void *ud) {
    metalio_decoder_t *dec = (metalio_decoder_t *)ud;
    return dec && dec->realloc_fn ? dec->realloc_fn(p, sz) : realloc(p, sz);
}

static void mp3_free_cb(void *p, void *ud) {
    metalio_decoder_t *dec = (metalio_decoder_t *)ud;
    if (dec && dec->free_fn) dec->free_fn(p);
    else free(p);
}

static void fallback_title_from_path(const char *path, char *out, size_t cap) {
    if (!path || !out || !cap) return;
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    const char *dot = strrchr(base, '.');
    size_t len = dot && dot > base ? (size_t)(dot - base) : strlen(base);
    if (len >= cap) len = cap - 1;
    memcpy(out, base, len);
    out[len] = '\0';
}

metalio_decoder_t *metalio_decoder_open(const char *path,
                                        metalio_alloc_fn alloc_fn,
                                        metalio_realloc_fn realloc_fn,
                                        metalio_free_fn free_fn) {
    if (!path || !metalio_audio_is_supported_ext(path)) return NULL;
    metalio_alloc_fn af = alloc_fn ? alloc_fn : malloc;
    metalio_free_fn ff = free_fn ? free_fn : free;

    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;

    metalio_decoder_t *dec = (metalio_decoder_t *)af(sizeof(metalio_decoder_t));
    if (!dec) {
        fclose(fp);
        return NULL;
    }
    memset(dec, 0, sizeof(*dec));
    dec->fp = fp;
    dec->alloc_fn = alloc_fn;
    dec->realloc_fn = realloc_fn;
    dec->free_fn = free_fn;

    const char *dot = strrchr(path, '.');
    dec->is_mp3 = (dot && !strcasecmp(dot, ".mp3"));

    if (dec->is_mp3) {
        metalio_id3_extract(fp, dec->title, sizeof(dec->title), dec->artist, sizeof(dec->artist));
        if (!dec->title[0]) fallback_title_from_path(path, dec->title, sizeof(dec->title));
        (void)fseek(fp, 0, SEEK_SET);

        drmp3_allocation_callbacks cbs = {
            .pUserData = dec,
            .onMalloc = mp3_alloc_cb,
            .onRealloc = mp3_realloc_cb,
            .onFree = mp3_free_cb,
        };
        if (!drmp3_init(&dec->mp3, mp3_on_read, mp3_on_seek, mp3_on_tell, NULL, dec,
                        alloc_fn ? &cbs : NULL)) {
            fclose(fp);
            ff(dec);
            return NULL;
        }
        dec->mp3_ready = true;
        dec->sample_rate = dec->mp3.sampleRate ? dec->mp3.sampleRate : 44100u;
        dec->channels = (uint16_t)(dec->mp3.channels ? dec->mp3.channels : 2u);
        if (dec->mp3.totalPCMFrameCount != DRMP3_UINT64_MAX && dec->mp3.totalPCMFrameCount > 0) {
            dec->duration_ms = (uint32_t)((dec->mp3.totalPCMFrameCount * 1000u) / dec->sample_rate);
        } else {
            /* Fast O(1) duration estimate for CBR/headerless MP3 files without full scan. */
            long fsz = 0;
            if (fseek(fp, 0, SEEK_END) == 0) fsz = ftell(fp);
            uint64_t audio_bytes = (fsz > (long)dec->mp3.streamStartOffset)
                ? (uint64_t)fsz - dec->mp3.streamStartOffset : 0;
            /* Seek back to start of audio stream via dr_mp3 */
            (void)drmp3_seek_to_pcm_frame(&dec->mp3, 0);
            uint32_t est_kbps = 128u;
            if (dec->mp3.dataSize >= 4u && dec->mp3.pData) {
                unsigned k = drmp3_hdr_bitrate_kbps(dec->mp3.pData);
                if (k >= 32u && k <= 320u) est_kbps = (uint32_t)k;
            }
            if (audio_bytes > 0) {
                dec->duration_ms = (uint32_t)((audio_bytes * 8u) / est_kbps);
            }
        }
    } else {
        fallback_title_from_path(path, dec->title, sizeof(dec->title));
        if (!metalio_wav_parse(fp, &dec->wav) ||
            fseek(fp, (long)dec->wav.data_offset, SEEK_SET) != 0) {
            fclose(fp);
            ff(dec);
            return NULL;
        }
        dec->sample_rate = dec->wav.sample_rate;
        dec->channels = dec->wav.channels;
        dec->duration_ms = dec->wav.duration_ms;
    }

    return dec;
}

void metalio_decoder_close(metalio_decoder_t *dec) {
    if (!dec) return;
    metalio_free_fn ff = dec->free_fn ? dec->free_fn : free;
    if (dec->mp3_ready) {
        drmp3_uninit(&dec->mp3);
        dec->mp3_ready = false;
    }
    if (dec->fp) {
        fclose(dec->fp);
        dec->fp = NULL;
    }
    ff(dec);
}

uint32_t metalio_decoder_sample_rate(const metalio_decoder_t *dec) {
    return dec ? dec->sample_rate : 0;
}

uint16_t metalio_decoder_channels(const metalio_decoder_t *dec) {
    return dec ? dec->channels : 0;
}

uint32_t metalio_decoder_duration_ms(const metalio_decoder_t *dec) {
    return dec ? dec->duration_ms : 0;
}

uint32_t metalio_decoder_position_ms(const metalio_decoder_t *dec) {
    if (!dec || !dec->sample_rate) return 0;
    return (uint32_t)((dec->played_frames * 1000u) / dec->sample_rate);
}

bool metalio_decoder_is_mp3(const metalio_decoder_t *dec) {
    return dec ? dec->is_mp3 : false;
}

const char *metalio_decoder_title(const metalio_decoder_t *dec) {
    return dec ? dec->title : "";
}

const char *metalio_decoder_artist(const metalio_decoder_t *dec) {
    return dec ? dec->artist : "";
}

bool metalio_decoder_seek_ms(metalio_decoder_t *dec, uint32_t target_ms) {
    if (!dec || !dec->sample_rate) return false;
    if (dec->duration_ms && target_ms > dec->duration_ms) target_ms = dec->duration_ms;
    uint64_t target_frame = ((uint64_t)target_ms * dec->sample_rate) / 1000u;

    if (dec->is_mp3) {
        if (!drmp3_seek_to_pcm_frame(&dec->mp3, target_frame)) return false;
        dec->played_frames = target_frame;
        return true;
    }
    uint32_t bpf = (uint32_t)dec->wav.channels * (uint32_t)(dec->wav.bits_per_sample / 8u);
    uint64_t byte_off = target_frame * bpf;
    if (byte_off > dec->wav.data_bytes) byte_off = dec->wav.data_bytes;
    byte_off -= (byte_off % bpf);
    if (fseek(dec->fp, (long)(dec->wav.data_offset + byte_off), SEEK_SET) != 0) return false;
    dec->wav_bytes_read = (uint32_t)byte_off;
    dec->played_frames = byte_off / bpf;
    return true;
}

int metalio_decoder_read_s16(metalio_decoder_t *dec, int16_t *out, size_t max_frames) {
    if (!dec || !out || !max_frames) return -1;
    if (dec->is_mp3) {
        drmp3_uint64 got = drmp3_read_pcm_frames_s16(&dec->mp3, max_frames, out);
        dec->played_frames += got;
        return (int)got;
    }

    uint32_t bpf = (uint32_t)dec->wav.channels * (uint32_t)(dec->wav.bits_per_sample / 8u);
    if (dec->wav_bytes_read >= dec->wav.data_bytes) return 0;
    uint32_t rem_bytes = dec->wav.data_bytes - dec->wav_bytes_read;
    size_t want_frames = rem_bytes / bpf;
    if (want_frames > max_frames) want_frames = max_frames;
    if (!want_frames) return 0;

    if (dec->wav.bits_per_sample == 16u) {
        size_t want_bytes = want_frames * bpf;
        size_t got_bytes = fread(out, 1, want_bytes, dec->fp);
        size_t got_frames = got_bytes / bpf;
        dec->wav_bytes_read += (uint32_t)(got_frames * bpf);
        dec->played_frames += got_frames;
        return (int)got_frames;
    }

    /* 8-bit unsigned PCM -> 16-bit signed PCM */
    uint8_t tmp[512];
    size_t samples_cap = sizeof(tmp) / dec->wav.channels;
    if (want_frames > samples_cap) want_frames = samples_cap;
    size_t got_bytes = fread(tmp, 1, want_frames * dec->wav.channels, dec->fp);
    size_t got_frames = got_bytes / dec->wav.channels;
    for (size_t i = 0; i < got_frames * dec->wav.channels; ++i) {
        out[i] = (int16_t)(((int)tmp[i] - 128) << 8);
    }
    dec->wav_bytes_read += (uint32_t)(got_frames * dec->wav.channels);
    dec->played_frames += got_frames;
    return (int)got_frames;
}
