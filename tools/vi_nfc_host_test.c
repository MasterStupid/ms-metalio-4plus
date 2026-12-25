/*
 * SPDX-FileCopyrightText: 2026 MasterStupid
 * SPDX-License-Identifier: Apache-2.0
 *
 * Host regression tests for Vietnamese Unicode NFC normalization and TXT auto-TOC.
 */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "book_index_cache.h"
#include "vi_nfc.h"

bool book_index_cache_prepare(const char *s, const char *t, uint32_t v, char *p, size_t c,
                              book_index_cache_header_t *k) {
    (void)s; (void)t; (void)v; (void)p; (void)c; (void)k;
    return false;
}
FILE *book_index_cache_open_read(const char *p, const book_index_cache_header_t *k) {
    (void)p; (void)k; return NULL;
}
FILE *book_index_cache_open_write(const char *p, const book_index_cache_header_t *k, char *t, size_t c) {
    (void)p; (void)k; (void)t; (void)c; return NULL;
}
bool book_index_cache_finish_write(FILE *f, const char *t, const char *p, bool ok) {
    (void)f; (void)t; (void)p; (void)ok; return false;
}

#include "book_txt.c"

static void test_all_vietnamese_nfc_compositions(void) {
    static const struct {
        char base;
        uint32_t shape;
        int row;
    } rows[12] = {
        {'a', 0,      0}, {'a', 0x0306, 1}, {'a', 0x0302, 2},
        {'e', 0,      3}, {'e', 0x0302, 4}, {'i', 0,      5},
        {'o', 0,      6}, {'o', 0x0302, 7}, {'o', 0x031B, 8},
        {'u', 0,      9}, {'u', 0x031B, 10}, {'y', 0,     11},
    };
    static const uint32_t tones[6] = {0, 0x0300, 0x0301, 0x0309, 0x0303, 0x0323};

    for (int upper = 0; upper <= 1; ++upper) {
        for (int r = 0; r < 12; ++r) {
            for (int t = 0; t < 6; ++t) {
                uint32_t expected = vi_nfc_vowel_pack(rows[r].row, t, upper != 0);
                assert(vi_nfc_fold_ascii(expected) == rows[r].base);

                char expected_utf8[8] = {0};
                size_t expected_len = vi_nfc_encode_utf8(expected, expected_utf8);

                /* Order 1: base + shape + tone */
                char buf1[16] = {0};
                size_t len1 = 0;
                buf1[len1++] = upper ? (char)(rows[r].base - 'a' + 'A') : rows[r].base;
                if (rows[r].shape) len1 += vi_nfc_encode_utf8(rows[r].shape, buf1 + len1);
                if (tones[t]) len1 += vi_nfc_encode_utf8(tones[t], buf1 + len1);
                size_t out1 = vi_nfc_normalize_in_place(buf1, len1);
                assert(out1 == expected_len);
                assert(memcmp(buf1, expected_utf8, expected_len) == 0);

                /* Order 2: base + tone + shape */
                char buf2[16] = {0};
                size_t len2 = 0;
                buf2[len2++] = upper ? (char)(rows[r].base - 'a' + 'A') : rows[r].base;
                if (tones[t]) len2 += vi_nfc_encode_utf8(tones[t], buf2 + len2);
                if (rows[r].shape) len2 += vi_nfc_encode_utf8(rows[r].shape, buf2 + len2);
                size_t out2 = vi_nfc_normalize_in_place(buf2, len2);
                assert(out2 == expected_len);
                assert(memcmp(buf2, expected_utf8, expected_len) == 0);
            }
        }
    }
    assert(vi_nfc_fold_ascii(0x0110) == 'd');
    assert(vi_nfc_fold_ascii(0x0111) == 'd');

    /* Full sentence NFD -> NFC check ("Tiếng Việt Nam đọc rất mượt") */
    char nfd[] = "Tie\xCC\x82\xCC\x81ng Vie\xCC\xA3\xCC\x82t Nam \xC4\x91o\xCC\xA3""c ra\xCC\x82\xCC\x81t mu\xCC\x9B\xCC\xA3o\xCC\x9B""t";
    /* Wait: test canonical Vietnamese NFD sequence for "Tiếng Việt đọc rất mượt" */
    char s[] = "Tie\xCC\x82\xCC\x81ng Vie\xCC\x82\xCC\xA3t \xC4\x91o\xCC\xA3""c ra\xCC\x82\xCC\x81t mu\xCC\x9Bo\xCC\x9B\xCC\xA3t";
    (void)nfd;
    size_t n = vi_nfc_normalize_in_place(s, strlen(s));
    const char *want = "Tiếng Việt đọc rất mượt";
    assert(n == strlen(want));
    assert(strcmp(s, want) == 0);
}

static void test_vietnamese_txt_toc_and_nfc_body(void) {
    char path[] = "/tmp/mstupid_vi_txt_test_XXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0);
    FILE *f = fdopen(fd, "wb");
    assert(f != NULL);

    /* Mix NFC, NFD headings, volumes, Roman numerals, special sections, and false positives */
    const char *doc =
        "Mở đầu\n"
        "Đây là đoạn mở đầu bằng chữ NFD: Tie\xCC\x82\xCC\x81ng Vie\xCC\x82\xCC\xA3t.\n\n"
        "Quyển 1: Khởi hành\n\n"
        "Chương 1: Ngày đầu tiên\n"
        "Chương trình hôm nay không phải là tiêu đề chương đâu nhé.\n"
        "Phần mềm này chạy rất mượt trên máy đọc sách.\n\n"
        "Chu\xCC\x9Bo\xCC\x9Bng 2: NFD Tiêu Đề\n"
        "Nội dung chương hai với nhiều dấu thanh: a\xCC\x86\xCC\x81 o\xCC\x9B\xCC\x89 u\xCC\x9B\xCC\x83.\n\n"
        "CHƯƠNG IV - Thử thách\n"
        "Một thử thách lớn trong rừng sâu.\n\n"
        "Hồi 12: Tái ngộ\n"
        "Hai người gặp lại nhau bên bờ sông.\n\n"
        "Quyển II: Trở về\n\n"
        "Phần 3: Đêm trăng\n"
        "Gió thổi nhẹ qua hàng tre.\n\n"
        "Ngoại truyện: Ký ức\n"
        "Ký ức xưa ùa về.\n\n"
        "Phụ lục\n"
        "Danh mục tài liệu tham khảo.\n";
    assert(fwrite(doc, 1, strlen(doc), f) == strlen(doc));
    assert(fclose(f) == 0);

    book_txt_t b = {0};
    assert(book_txt_open(&b, path) == ESP_OK);

    size_t nav_count = b.nav_count;
    assert(nav_count == 10);

    const char *expected_titles[10] = {
        "Mở đầu",
        "Quyển 1: Khởi hành",
        "Chương 1: Ngày đầu tiên",
        "Chương 2: NFD Tiêu Đề",
        "CHƯƠNG IV - Thử thách",
        "Hồi 12: Tái ngộ",
        "Quyển II: Trở về",
        "Phần 3: Đêm trăng",
        "Ngoại truyện: Ký ức",
        "Phụ lục",
    };
    char title[161];
    for (size_t i = 0; i < nav_count; ++i) {
        assert(book_txt_title(&b, i, true, title, sizeof(title)) == ESP_OK);
        if (strcmp(title, expected_titles[i]) != 0) {
            fprintf(stderr, "Mismatch at %zu: got '%s', expected '%s'\n", i, title, expected_titles[i]);
            assert(0);
        }
        /* False positives must NEVER appear */
        assert(strstr(title, "Chương trình") == NULL);
        assert(strstr(title, "Phần mềm") == NULL);
    }
    assert(b.volume_count >= 2);

    /* Load full chapter 0 and verify NFD body normalized cleanly to NFC */
    char *utf8 = NULL;
    size_t len = 0;
    assert(book_txt_load(&b, 0, &utf8, &len) == ESP_OK);
    assert(utf8 != NULL && len > 0);
    assert(strstr(utf8, "Tiếng Việt") != NULL);
    /* Ensure zero uncomposed Vietnamese combining marks remain */
    assert(strstr(utf8, "\xCC\x82") == NULL);
    assert(strstr(utf8, "\xCC\x9B") == NULL);
    free(utf8);

    book_txt_close(&b);
    unlink(path);
}

int main(void) {
    test_all_vietnamese_nfc_compositions();
    test_vietnamese_txt_toc_and_nfc_body();
    puts("PASS: Vietnamese NFC composition (134 letters, both mark orders) and Vietnamese TXT auto-TOC");
    return 0;
}
