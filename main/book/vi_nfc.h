/*
 * SPDX-FileCopyrightText: 2026 MasterStupid
 * SPDX-License-Identifier: Apache-2.0
 *
 * Vietnamese Unicode NFC composition (NFD combining marks -> canonical precomposed NFC).
 * Header-only, zero-allocation, O(1) streaming composition safe for EPUB/TXT/title pipelines.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static inline bool vi_nfc_is_mark(uint32_t cp) {
    return cp == 0x0300 || cp == 0x0301 || cp == 0x0302 || cp == 0x0303 ||
           cp == 0x0306 || cp == 0x0309 || cp == 0x031B || cp == 0x0323;
}

static inline size_t vi_nfc_decode_utf8(const unsigned char *s, size_t n, uint32_t *cp) {
    if (!n) return 0;
    if (s[0] < 0x80) { *cp = s[0]; return 1; }
    size_t k = s[0] >= 0xC2 && s[0] <= 0xDF ? 2 :
               s[0] >= 0xE0 && s[0] <= 0xEF ? 3 :
               s[0] >= 0xF0 && s[0] <= 0xF4 ? 4 : 0;
    if (!k || k > n) return 0;
    uint32_t v = s[0] & (0x7Fu >> k);
    for (size_t i = 1; i < k; ++i) {
        if ((s[i] & 0xC0u) != 0x80u) return 0;
        v = (v << 6) | (s[i] & 0x3Fu);
    }
    *cp = v;
    return k;
}

static inline size_t vi_nfc_encode_utf8(uint32_t cp, char out[4]) {
    if (cp < 0x80) { out[0] = (char)cp; return 1; }
    if (cp < 0x800) {
        out[0] = (char)(0xC0u | (cp >> 6));
        out[1] = (char)(0x80u | (cp & 0x3Fu));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0u | (cp >> 12));
        out[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[2] = (char)(0x80u | (cp & 0x3Fu));
        return 3;
    }
    out[0] = (char)(0xF0u | (cp >> 18));
    out[1] = (char)(0x80u | ((cp >> 12) & 0x3Fu));
    out[2] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
    out[3] = (char)(0x80u | (cp & 0x3Fu));
    return 4;
}

/*
 * 12 Vietnamese vowel rows (a, ă, â, e, ê, i, o, ô, ơ, u, ư, y),
 * 6 tone columns: [0]=none, [1]=grave(0300), [2]=acute(0301), [3]=hook(0309), [4]=tilde(0303), [5]=dot(0323).
 */
static inline bool vi_nfc_vowel_unpack(uint32_t cp, int *row, int *tone, bool *upper) {
    static const uint16_t lower_tbl[12][6] = {
        {0x0061, 0x00E0, 0x00E1, 0x1EA3, 0x00E3, 0x1EA1}, /* a */
        {0x0103, 0x1EB1, 0x1EAF, 0x1EB3, 0x1EB5, 0x1EB7}, /* ă */
        {0x00E2, 0x1EA7, 0x1EA5, 0x1EA9, 0x1EAB, 0x1EAD}, /* â */
        {0x0065, 0x00E8, 0x00E9, 0x1EBB, 0x1EBD, 0x1EB9}, /* e */
        {0x00EA, 0x1EC1, 0x1EBF, 0x1EC3, 0x1EC5, 0x1EC7}, /* ê */
        {0x0069, 0x00EC, 0x00ED, 0x1EC9, 0x0129, 0x1ECB}, /* i */
        {0x006F, 0x00F2, 0x00F3, 0x1ECF, 0x00F5, 0x1ECD}, /* o */
        {0x00F4, 0x1ED3, 0x1ED1, 0x1ED5, 0x1ED7, 0x1ED9}, /* ô */
        {0x01A1, 0x1EDD, 0x1EDB, 0x1EDF, 0x1EE1, 0x1EE3}, /* ơ */
        {0x0075, 0x00F9, 0x00FA, 0x1EE7, 0x0169, 0x1EE5}, /* u */
        {0x01B0, 0x1EEB, 0x1EE9, 0x1EED, 0x1EEF, 0x1EF1}, /* ư */
        {0x0079, 0x1EF3, 0x00FD, 0x1EF7, 0x1EF9, 0x1EF5}, /* y */
    };
    static const uint16_t upper_tbl[12][6] = {
        {0x0041, 0x00C0, 0x00C1, 0x1EA2, 0x00C3, 0x1EA0}, /* A */
        {0x0102, 0x1EB0, 0x1EAE, 0x1EB2, 0x1EB4, 0x1EB6}, /* Ă */
        {0x00C2, 0x1EA6, 0x1EA4, 0x1EA8, 0x1EAA, 0x1EAC}, /* Â */
        {0x0045, 0x00C8, 0x00C9, 0x1EBA, 0x1EBC, 0x1EB8}, /* E */
        {0x00CA, 0x1EC0, 0x1EBE, 0x1EC2, 0x1EC4, 0x1EC6}, /* Ê */
        {0x0049, 0x00CC, 0x00CD, 0x1EC8, 0x0128, 0x1ECA}, /* I */
        {0x004F, 0x00D2, 0x00D3, 0x1ECE, 0x00D5, 0x1ECC}, /* O */
        {0x00D4, 0x1ED2, 0x1ED0, 0x1ED4, 0x1ED6, 0x1ED8}, /* Ô */
        {0x01A0, 0x1EDC, 0x1EDA, 0x1EDE, 0x1EE0, 0x1EE2}, /* Ơ */
        {0x0055, 0x00D9, 0x00DA, 0x1EE6, 0x0168, 0x1EE4}, /* U */
        {0x01AF, 0x1EEA, 0x1EE8, 0x1EEC, 0x1EEE, 0x1EF0}, /* Ư */
        {0x0059, 0x1EF2, 0x00DD, 0x1EF6, 0x1EF8, 0x1EF4}, /* Y */
    };
    if (cp > 0x1EFF) return false;
    for (int r = 0; r < 12; ++r) {
        for (int t = 0; t < 6; ++t) {
            if (lower_tbl[r][t] == cp) { *row = r; *tone = t; *upper = false; return true; }
            if (upper_tbl[r][t] == cp) { *row = r; *tone = t; *upper = true; return true; }
        }
    }
    return false;
}

static inline uint32_t vi_nfc_vowel_pack(int row, int tone, bool upper) {
    static const uint16_t lower_tbl[12][6] = {
        {0x0061, 0x00E0, 0x00E1, 0x1EA3, 0x00E3, 0x1EA1},
        {0x0103, 0x1EB1, 0x1EAF, 0x1EB3, 0x1EB5, 0x1EB7},
        {0x00E2, 0x1EA7, 0x1EA5, 0x1EA9, 0x1EAB, 0x1EAD},
        {0x0065, 0x00E8, 0x00E9, 0x1EBB, 0x1EBD, 0x1EB9},
        {0x00EA, 0x1EC1, 0x1EBF, 0x1EC3, 0x1EC5, 0x1EC7},
        {0x0069, 0x00EC, 0x00ED, 0x1EC9, 0x0129, 0x1ECB},
        {0x006F, 0x00F2, 0x00F3, 0x1ECF, 0x00F5, 0x1ECD},
        {0x00F4, 0x1ED3, 0x1ED1, 0x1ED5, 0x1ED7, 0x1ED9},
        {0x01A1, 0x1EDD, 0x1EDB, 0x1EDF, 0x1EE1, 0x1EE3},
        {0x0075, 0x00F9, 0x00FA, 0x1EE7, 0x0169, 0x1EE5},
        {0x01B0, 0x1EEB, 0x1EE9, 0x1EED, 0x1EEF, 0x1EF1},
        {0x0079, 0x1EF3, 0x00FD, 0x1EF7, 0x1EF9, 0x1EF5},
    };
    static const uint16_t upper_tbl[12][6] = {
        {0x0041, 0x00C0, 0x00C1, 0x1EA2, 0x00C3, 0x1EA0},
        {0x0102, 0x1EB0, 0x1EAE, 0x1EB2, 0x1EB4, 0x1EB6},
        {0x00C2, 0x1EA6, 0x1EA4, 0x1EA8, 0x1EAA, 0x1EAC},
        {0x0045, 0x00C8, 0x00C9, 0x1EBA, 0x1EBC, 0x1EB8},
        {0x00CA, 0x1EC0, 0x1EBE, 0x1EC2, 0x1EC4, 0x1EC6},
        {0x0049, 0x00CC, 0x00CD, 0x1EC8, 0x0128, 0x1ECA},
        {0x004F, 0x00D2, 0x00D3, 0x1ECE, 0x00D5, 0x1ECC},
        {0x00D4, 0x1ED2, 0x1ED0, 0x1ED4, 0x1ED6, 0x1ED8},
        {0x01A0, 0x1EDC, 0x1EDA, 0x1EDE, 0x1EE0, 0x1EE2},
        {0x0055, 0x00D9, 0x00DA, 0x1EE6, 0x0168, 0x1EE4},
        {0x01AF, 0x1EEA, 0x1EE8, 0x1EEC, 0x1EEE, 0x1EF0},
        {0x0059, 0x1EF2, 0x00DD, 0x1EF6, 0x1EF8, 0x1EF4},
    };
    return upper ? upper_tbl[row][tone] : lower_tbl[row][tone];
}

/* Compose a Vietnamese base/precomposed codepoint with one combining mark; returns 0 if not composable. */
static inline uint32_t vi_nfc_compose(uint32_t base, uint32_t mark) {
    int row = 0, tone = 0;
    bool upper = false;
    if (!vi_nfc_vowel_unpack(base, &row, &tone, &upper)) return 0;
    if (mark == 0x0306 && row == 0) return vi_nfc_vowel_pack(1, tone, upper);      /* a + breve -> ă */
    if (mark == 0x0302 && row == 0) return vi_nfc_vowel_pack(2, tone, upper);      /* a + circumflex -> â */
    if (mark == 0x0302 && row == 3) return vi_nfc_vowel_pack(4, tone, upper);      /* e + circumflex -> ê */
    if (mark == 0x0302 && row == 6) return vi_nfc_vowel_pack(7, tone, upper);      /* o + circumflex -> ô */
    if (mark == 0x031B && row == 6) return vi_nfc_vowel_pack(8, tone, upper);      /* o + horn -> ơ */
    if (mark == 0x031B && row == 9) return vi_nfc_vowel_pack(10, tone, upper);     /* u + horn -> ư */
    if (tone == 0) {
        int next_tone = mark == 0x0300 ? 1 : mark == 0x0301 ? 2 :
                        mark == 0x0309 ? 3 : mark == 0x0303 ? 4 :
                        mark == 0x0323 ? 5 : 0;
        if (next_tone) return vi_nfc_vowel_pack(row, next_tone, upper);
    }
    return 0;
}

/*
 * Append one UTF-8 character to buf[0..*len-1], composing with the previous character
 * if it is a Vietnamese combining mark and stays >= min_start.
 * Caller must guarantee buf has at least *len + n bytes (composed NFC is always <= original bytes).
 */
static inline void vi_nfc_append_utf8(char *buf, size_t *len, size_t min_start,
                                      const char *bytes, size_t n) {
    if (n == 2 && (unsigned char)bytes[0] >= 0xCC && (unsigned char)bytes[0] <= 0xCD && *len > min_start) {
        uint32_t mark = 0;
        if (vi_nfc_decode_utf8((const unsigned char *)bytes, n, &mark) == 2 && vi_nfc_is_mark(mark)) {
            size_t prev = *len - 1;
            while (prev > min_start && ((unsigned char)buf[prev] & 0xC0u) == 0x80u) --prev;
            uint32_t base = 0;
            size_t prev_len = vi_nfc_decode_utf8((const unsigned char *)buf + prev, *len - prev, &base);
            if (prev_len == *len - prev) {
                uint32_t composed = vi_nfc_compose(base, mark);
                if (composed) {
                    char enc[4];
                    size_t enc_len = vi_nfc_encode_utf8(composed, enc);
                    memcpy(buf + prev, enc, enc_len);
                    *len = prev + enc_len;
                    return;
                }
            }
        }
    }
    memcpy(buf + *len, bytes, n);
    *len += n;
}

/* Normalize a UTF-8 buffer in place; returns new byte length (always <= len) and NUL-terminates. */
static inline size_t vi_nfc_normalize_in_place(char *buf, size_t len) {
    if (!buf || !len) return 0;
    size_t out = 0, i = 0;
    while (i < len) {
        uint32_t cp = 0;
        size_t n = vi_nfc_decode_utf8((const unsigned char *)buf + i, len - i, &cp);
        if (!n) n = 1;
        char tmp[4];
        memcpy(tmp, buf + i, n);
        vi_nfc_append_utf8(buf, &out, 0, tmp, n);
        i += n;
    }
    buf[out] = 0;
    return out;
}

/* Fold any ASCII or Vietnamese precomposed letter to lowercase ASCII; returns 0 if not Latin/Vietnamese. */
static inline char vi_nfc_fold_ascii(uint32_t cp) {
    if (cp >= 'a' && cp <= 'z') return (char)cp;
    if (cp >= 'A' && cp <= 'Z') return (char)(cp + ('a' - 'A'));
    if (cp == 0x0110 || cp == 0x0111) return 'd';
    int row = 0, tone = 0;
    bool upper = false;
    if (vi_nfc_vowel_unpack(cp, &row, &tone, &upper)) {
        static const char base[12] = {'a','a','a','e','e','i','o','o','o','u','u','y'};
        return base[row];
    }
    return 0;
}
