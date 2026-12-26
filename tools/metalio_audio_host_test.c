/*
 * SPDX-FileCopyrightText: 2026 MasterStupid
 * SPDX-License-Identifier: Apache-2.0
 *
 * Host regression test for Metalio S31 audio DSP, resampler, WAV parser,
 * ID3v2/ID3v1 Vietnamese tag extraction, and BH1098G Bluetooth AT parser.
 */
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "metalio_audio_core.h"

static void write_le16(FILE *f, uint16_t v) {
    uint8_t b[2] = {(uint8_t)(v & 0xFF), (uint8_t)(v >> 8)};
    assert(fwrite(b, 1, 2, f) == 2);
}

static void write_le32(FILE *f, uint32_t v) {
    uint8_t b[4] = {(uint8_t)(v & 0xFF), (uint8_t)((v >> 8) & 0xFF),
                    (uint8_t)((v >> 16) & 0xFF), (uint8_t)(v >> 24)};
    assert(fwrite(b, 1, 4, f) == 4);
}

static void test_volume_and_resampler(void) {
    /* Quadratic volume curve boundaries */
    assert(metalio_pcm_scale_slot32(10000, 0) == 0);
    assert(metalio_pcm_scale_slot32(10000, 100) == 10000 * 65536);
    assert(metalio_pcm_scale_slot32(10000, 50) == (int32_t)((int64_t)10000 * (2500u * 65536u / 10000u)));
    assert(metalio_pcm_scale_slot32(10000, 150) == metalio_pcm_scale_slot32(10000, 100));

    /* 1:1 16 kHz stereo downmix -> identical L/R 32-bit slots */
    metalio_resampler_t rs;
    metalio_resampler_init(&rs, 16000, 16000);
    int16_t st16[8] = {1000, 3000, -2000, -4000, 0, 0, 500, -500};
    int32_t slots[16] = {0};
    size_t consumed = 0;
    size_t out = metalio_resampler_process_i2s32(&rs, st16, 4, 2, 100, slots, 8, &consumed);
    assert(out == 4 && consumed == 4);
    assert(slots[0] == 2000 * 65536 && slots[1] == slots[0]);
    assert(slots[2] == -3000 * 65536 && slots[3] == slots[2]);
    assert(slots[6] == 0 && slots[7] == 0);

    /* 44.1 kHz -> 16 kHz resampling ratio accuracy across multiple chunks */
    metalio_resampler_init(&rs, 44100, 16000);
    int16_t chunk[441];
    for (int i = 0; i < 441; ++i) chunk[i] = (int16_t)(10000.0 * sin(2.0 * 3.14159265 * i / 44.1));
    size_t total_out = 0;
    for (int c = 0; c < 100; ++c) {
        size_t pos = 0;
        while (pos < 441) {
            size_t used = 0;
            int32_t outbuf[512];
            size_t got = metalio_resampler_process_i2s32(&rs, chunk + pos, 441 - pos, 1, 80, outbuf, 256, &used);
            total_out += got;
            assert(used > 0);
            pos += used;
        }
    }
    /* 100 * 441 = 44100 frames (1.0 s) should produce ~16000 output frames */
    assert(total_out >= 15990 && total_out <= 16010);
}

static void test_wav_decoder_and_seek(void) {
    char path[] = "/tmp/mstupid-wav-XXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0);
    close(fd);
    char wavpath[64];
    snprintf(wavpath, sizeof(wavpath), "%s.wav", path);
    unlink(path);

    FILE *f = fopen(wavpath, "wb");
    assert(f != NULL);
    /* Write RIFF/WAVE with a JUNK chunk before data to test chunk skipping */
    uint32_t frames = 16000; /* 1 second @ 16 kHz mono 16-bit */
    uint32_t data_bytes = frames * 2;
    assert(fwrite("RIFF", 1, 4, f) == 4);
    write_le32(f, 4 + 24 + 12 + 8 + data_bytes);
    assert(fwrite("WAVE", 1, 4, f) == 4);
    assert(fwrite("fmt ", 1, 4, f) == 4);
    write_le32(f, 16);
    write_le16(f, 1); /* PCM */
    write_le16(f, 1); /* mono */
    write_le32(f, 16000);
    write_le32(f, 32000);
    write_le16(f, 2);
    write_le16(f, 16);
    assert(fwrite("JUNK", 1, 4, f) == 4);
    write_le32(f, 4);
    write_le32(f, 0xDEADBEEFu);
    assert(fwrite("data", 1, 4, f) == 4);
    write_le32(f, data_bytes);
    for (uint32_t i = 0; i < frames; ++i) {
        write_le16(f, (uint16_t)(int16_t)(i & 0x3FFF));
    }
    fclose(f);

    metalio_decoder_t *dec = metalio_decoder_open(wavpath, NULL, NULL, NULL);
    assert(dec != NULL);
    assert(!metalio_decoder_is_mp3(dec));
    assert(metalio_decoder_sample_rate(dec) == 16000);
    assert(metalio_decoder_channels(dec) == 1);
    assert(metalio_decoder_duration_ms(dec) == 1000);

    int16_t buf[512];
    int n = metalio_decoder_read_s16(dec, buf, 512);
    assert(n == 512 && buf[0] == 0 && buf[100] == 100);
    assert(metalio_decoder_seek_ms(dec, 500));
    assert(metalio_decoder_position_ms(dec) == 500);
    n = metalio_decoder_read_s16(dec, buf, 64);
    assert(n == 64 && buf[0] == (int16_t)(8000 & 0x3FFF));

    metalio_decoder_close(dec);
    unlink(wavpath);
}

static void test_id3_vietnamese_and_bt_parser(void) {
    /* Build synthetic ID3v2.4 tag with UTF-8 Vietnamese TIT2 and UTF-16LE TPE1 */
    char path[] = "/tmp/mstupid-id3-XXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0);
    FILE *f = fdopen(fd, "w+b");
    assert(f != NULL);

    const char *vi_title = "Nắng Ấm Quê Hương";
    size_t tlen = strlen(vi_title);
    /* UTF-16LE with BOM for "Sơn Tùng" */
    const uint16_t artist_u16[] = {0xFEFF, 'S', 0x01A1, 'n', ' ', 'T', 0x00F9, 'n', 'g'};
    size_t alen = sizeof(artist_u16);

    uint32_t f1_sz = (uint32_t)(1 + tlen);
    uint32_t f2_sz = (uint32_t)(1 + alen);
    uint32_t tag_sz = 10 + f1_sz + 10 + f2_sz;

    uint8_t hdr[10] = {'I', 'D', '3', 4, 0, 0,
                       (uint8_t)((tag_sz >> 21) & 0x7F), (uint8_t)((tag_sz >> 14) & 0x7F),
                       (uint8_t)((tag_sz >> 7) & 0x7F), (uint8_t)(tag_sz & 0x7F)};
    assert(fwrite(hdr, 1, 10, f) == 10);

    uint8_t fh1[10] = {'T', 'I', 'T', '2', 0, 0, 0, (uint8_t)f1_sz, 0, 0};
    assert(fwrite(fh1, 1, 10, f) == 10);
    uint8_t enc_utf8 = 3;
    assert(fwrite(&enc_utf8, 1, 1, f) == 1);
    assert(fwrite(vi_title, 1, tlen, f) == tlen);

    uint8_t fh2[10] = {'T', 'P', 'E', '1', 0, 0, 0, (uint8_t)f2_sz, 0, 0};
    assert(fwrite(fh2, 1, 10, f) == 10);
    uint8_t enc_u16 = 1;
    assert(fwrite(&enc_u16, 1, 1, f) == 1);
    for (size_t i = 0; i < sizeof(artist_u16) / sizeof(artist_u16[0]); ++i) {
        write_le16(f, artist_u16[i]);
    }
    fflush(f);

    char title[96] = {0}, artist[64] = {0};
    metalio_id3_extract(f, title, sizeof(title), artist, sizeof(artist));
    assert(strcmp(title, "Nắng Ấm Quê Hương") == 0);
    assert(strcmp(artist, "Sơn Tùng") == 0);
    fclose(f);
    unlink(path);

    /* BH1098G Bluetooth discovery line parsing */
    metalio_bt_device_t dev;
    assert(metalio_bh_parse_bt_line("AT+BT:363154329632AirPods Pro\r\n", &dev));
    assert(strcmp(dev.addr, "363154329632") == 0);
    assert(strcmp(dev.name, "AirPods Pro") == 0);
    assert(metalio_bh_parse_bt_line("AT+BT:aabbccddeeff", &dev));
    assert(strcmp(dev.addr, "AABBCCDDEEFF") == 0);
    assert(strcmp(dev.name, "BT-EEFF") == 0);
    assert(!metalio_bh_parse_bt_line("AT+BT:12345too_short", &dev));
    assert(!metalio_bh_parse_bt_line("INQ COMPLETE", &dev));

    /* Extension checks */
    assert(metalio_audio_is_supported_ext("/sdcard/music/nhac.MP3"));
    assert(metalio_audio_is_supported_ext("/sdcard/music/test.wav"));
    assert(!metalio_audio_is_supported_ext("/sdcard/books/sach.epub"));
}

int main(void) {
    test_volume_and_resampler();
    test_wav_decoder_and_seek();
    test_id3_vietnamese_and_bt_parser();
    puts("PASS: metalio_audio DSP, 44.1k->16k resampler, WAV seek, ID3v2 UTF-8/UTF-16 Vietnamese tags, and BH1098G BT parser");
    return 0;
}
