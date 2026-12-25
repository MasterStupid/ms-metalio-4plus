/*
 * SPDX-FileCopyrightText: 2026 MasterStupid
 * SPDX-License-Identifier: Apache-2.0
 *
 * Native Vietnamese Telex input engine (header-only, zero heap allocation).
 * Supports aa->â, aw->ă, ee->ê, oo->ô, ow->ơ, uw->ư, uow->ươ, standalone w->ư,
 * dd->đ, tone keys s/f/r/x/j/z, modern canonical tone placement, automatic
 * tone relocation, and double-key undo for seamless English fallback.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "ui_text_edit.h"

typedef struct {
    bool standalone_w;
    size_t standalone_w_cursor;
} ui_vi_telex_state_t;

static inline size_t vi_telex_decode(const unsigned char *s, size_t n, uint32_t *cp) {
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

static inline size_t vi_telex_encode(uint32_t cp, char out[4]) {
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

/* Rows: 0=a, 1=ă, 2=â, 3=e, 4=ê, 5=i, 6=o, 7=ô, 8=ơ, 9=u, 10=ư, 11=y */
/* Tones: 0=none, 1=huyền(f), 2=sắc(s), 3=hỏi(r), 4=ngã(x), 5=nặng(j) */
static inline const uint16_t (*vi_telex_table(bool upper))[6] {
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
    return upper ? upper_tbl : lower_tbl;
}

static inline bool vi_telex_vowel_unpack(uint32_t cp, int *row, int *tone, bool *upper) {
    if (cp > 0x1EFF) return false;
    const uint16_t (*lo)[6] = vi_telex_table(false);
    const uint16_t (*hi)[6] = vi_telex_table(true);
    for (int r = 0; r < 12; ++r) {
        for (int t = 0; t < 6; ++t) {
            if (lo[r][t] == cp) { *row = r; *tone = t; *upper = false; return true; }
            if (hi[r][t] == cp) { *row = r; *tone = t; *upper = true; return true; }
        }
    }
    return false;
}

static inline uint32_t vi_telex_vowel_pack(int row, int tone, bool upper) {
    return vi_telex_table(upper)[row][tone];
}

static inline bool vi_telex_is_word_char(uint32_t cp) {
    if ((cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z')) return true;
    if (cp == 0x0110 || cp == 0x0111) return true;
    int r, t; bool u;
    return vi_telex_vowel_unpack(cp, &r, &t, &u);
}

static inline bool vi_telex_is_shaped_row(int row) {
    return row == 1 || row == 2 || row == 4 || row == 7 || row == 8 || row == 10;
}

static inline size_t vi_telex_extract_word(const ui_text_edit_t *edit, size_t *word_start,
                                           uint32_t cps[16]) {
    size_t pos = edit->cursor;
    size_t starts[16];
    uint32_t rev[16];
    size_t count = 0;
    while (pos > 0 && count < 16) {
        size_t prev = pos - 1;
        while (prev > 0 && ((unsigned char)edit->text[prev] & 0xC0u) == 0x80u) --prev;
        uint32_t cp = 0;
        size_t n = vi_telex_decode((const unsigned char *)edit->text + prev, pos - prev, &cp);
        if (n != pos - prev || !vi_telex_is_word_char(cp)) break;
        starts[count] = prev;
        rev[count] = cp;
        ++count;
        pos = prev;
    }
    *word_start = count ? starts[count - 1] : edit->cursor;
    for (size_t i = 0; i < count; ++i) cps[i] = rev[count - 1 - i];
    return count;
}

static inline bool vi_telex_replace_word(ui_text_edit_t *edit, size_t word_start,
                                         const uint32_t *cps, size_t count) {
    char encoded[64];
    size_t enc_len = 0;
    for (size_t i = 0; i < count; ++i) {
        char buf[4];
        size_t k = vi_telex_encode(cps[i], buf);
        if (enc_len + k >= sizeof(encoded)) return false;
        memcpy(encoded + enc_len, buf, k);
        enc_len += k;
    }
    size_t total = strlen(edit->text);
    size_t old_len = edit->cursor - word_start;
    size_t tail_len = total - edit->cursor;
    if (word_start + enc_len + tail_len >= edit->capacity) return false;
    memmove(edit->text + word_start + enc_len, edit->text + edit->cursor, tail_len + 1);
    memcpy(edit->text + word_start, encoded, enc_len);
    edit->cursor = word_start + enc_len;
    (void)old_len;
    return true;
}

static inline size_t vi_telex_collect_vowels(const uint32_t *cps, size_t n, size_t out[16]) {
    size_t vc = 0;
    int r, t; bool u;
    for (size_t i = 0; i < n; ++i) {
        if (!vi_telex_vowel_unpack(cps[i], &r, &t, &u)) continue;
        /* Skip 'u' in initial 'qu' when followed by another vowel (quá, quý, quốc). */
        if (i == 1 && (cps[0] == 'q' || cps[0] == 'Q') && r == 9 && i + 1 < n) {
            int nr, nt; bool nu;
            if (vi_telex_vowel_unpack(cps[i + 1], &nr, &nt, &nu)) continue;
        }
        /* Skip 'i' in initial 'gi' when followed by another vowel (giá, giờ, giữ, giường). */
        if (i == 1 && (cps[0] == 'g' || cps[0] == 'G') && r == 5 && i + 1 < n) {
            int nr, nt; bool nu;
            if (vi_telex_vowel_unpack(cps[i + 1], &nr, &nt, &nu)) continue;
        }
        out[vc++] = i;
    }
    return vc;
}

static inline int vi_telex_tone_target(const uint32_t *cps, size_t n) {
    size_t v[16];
    size_t vc = vi_telex_collect_vowels(cps, n, v);
    if (!vc) return -1;

    /* 1. Prefer shaped vowels (ă, â, ê, ô, ơ, ư); for ươ always pick ơ. */
    int shaped = -1, horn_o = -1;
    for (size_t i = 0; i < vc; ++i) {
        int r = -1, t = 0; bool u = false;
        if (!vi_telex_vowel_unpack(cps[v[i]], &r, &t, &u)) continue;
        if (r == 8) horn_o = (int)v[i];
        if (vi_telex_is_shaped_row(r)) shaped = (int)v[i];
    }
    if (horn_o >= 0) return horn_o;
    if (shaped >= 0) return shaped;

    /* 2. Single vowel. */
    if (vc == 1) return (int)v[0];

    /* 3. Two-vowel cluster: closed syllable or modern oa/oe/uy -> second vowel; else first. */
    if (vc == 2) {
        if (v[1] + 1 < n) return (int)v[1];
        int r0 = -1, r1 = -1, t = 0; bool u = false;
        vi_telex_vowel_unpack(cps[v[0]], &r0, &t, &u);
        vi_telex_vowel_unpack(cps[v[1]], &r1, &t, &u);
        if ((r0 == 6 && (r1 == 0 || r1 == 3)) || (r0 == 9 && r1 == 11)) return (int)v[1];
        return (int)v[0];
    }

    /* 4. Three or more vowels -> middle vowel. */
    return (int)v[1];
}

static inline int vi_telex_extract_tone(uint32_t *cps, size_t n, bool clear_all) {
    int existing = 0;
    for (size_t i = 0; i < n; ++i) {
        int r, t; bool u;
        if (vi_telex_vowel_unpack(cps[i], &r, &t, &u) && t != 0) {
            existing = t;
            if (clear_all) cps[i] = vi_telex_vowel_pack(r, 0, u);
        }
    }
    return existing;
}

static inline void vi_telex_set_tone(uint32_t *cps, size_t n, int tone) {
    vi_telex_extract_tone(cps, n, true);
    if (!tone) return;
    int idx = vi_telex_tone_target(cps, n);
    if (idx < 0) return;
    int r, t; bool u;
    if (vi_telex_vowel_unpack(cps[idx], &r, &t, &u)) {
        cps[idx] = vi_telex_vowel_pack(r, tone, u);
    }
}

static inline int vi_telex_tone_from_key(char lk) {
    switch (lk) {
        case 'f': return 1; /* huyền */
        case 's': return 2; /* sắc */
        case 'r': return 3; /* hỏi */
        case 'x': return 4; /* ngã */
        case 'j': return 5; /* nặng */
        default: return 0;
    }
}

/*
 * Apply one quick-bar tone command (tone: 1=huyền, 2=sắc, 3=hỏi, 4=ngã, 5=nặng, 0=clear).
 * Returns true if the buffer changed, false if the current word has no vowel or tone unchanged.
 */
static inline bool vi_telex_apply_tone_button(ui_text_edit_t *edit, int tone, ui_vi_telex_state_t *state) {
    if (!edit || !edit->text) return false;
    if (state) state->standalone_w = false;
    size_t word_start = 0;
    uint32_t cps[16];
    size_t n = vi_telex_extract_word(edit, &word_start, cps);
    if (!n) return false;
    int existing = vi_telex_extract_tone(cps, n, false);
    if (tone == 0) {
        if (!existing) return false;
        vi_telex_extract_tone(cps, n, true);
        return vi_telex_replace_word(edit, word_start, cps, n);
    }
    if (vi_telex_tone_target(cps, n) < 0) return false;
    vi_telex_set_tone(cps, n, existing == tone ? 0 : tone);
    return vi_telex_replace_word(edit, word_start, cps, n);
}

/*
 * Process one ASCII letter key ('a'..'z' or 'A'..'Z') in Vietnamese Telex mode.
 * Modifies edit->text in place; returns true if the text changed, false if capacity prevented insertion.
 */
static inline bool vi_telex_input(ui_text_edit_t *edit, char key, ui_vi_telex_state_t *state) {
    if (!edit || !edit->text) return false;
    bool upper_key = (key >= 'A' && key <= 'Z');
    char lk = upper_key ? (char)(key + ('a' - 'A')) : key;
    if (lk < 'a' || lk > 'z') {
        if (state) state->standalone_w = false;
        char s[2] = {key, 0};
        return ui_text_edit_insert(edit, s);
    }

    bool was_standalone_w = state && state->standalone_w && state->standalone_w_cursor == edit->cursor;
    if (state) state->standalone_w = false;

    size_t word_start = 0;
    uint32_t cps[16];
    size_t n = vi_telex_extract_word(edit, &word_start, cps);

    /* 1. d -> đ (initial d/D in syllable) or undo đ + d -> d...d */
    if (lk == 'd' && n >= 1 && n <= 7) {
        if (cps[0] == 'd' || cps[0] == 'D') {
            cps[0] = (cps[0] == 'D') ? 0x0110 : 0x0111;
            return vi_telex_replace_word(edit, word_start, cps, n);
        }
        if (cps[0] == 0x0110 || cps[0] == 0x0111) {
            cps[0] = (cps[0] == 0x0110) ? 'D' : 'd';
            if (n < 16) cps[n++] = (uint32_t)(unsigned char)key;
            return vi_telex_replace_word(edit, word_start, cps, n);
        }
    }

    /* 2. Circumflex keys: aa -> â, ee -> ê, oo -> ô (and undo on 3rd press) */
    if ((lk == 'a' || lk == 'e' || lk == 'o') && n >= 1) {
        int plain_row = lk == 'a' ? 0 : lk == 'e' ? 3 : 6;
        int hat_row   = lk == 'a' ? 2 : lk == 'e' ? 4 : 7;
        for (size_t i = n; i > 0; --i) {
            int r, t; bool u;
            if (!vi_telex_vowel_unpack(cps[i - 1], &r, &t, &u)) continue;
            if (r == plain_row) {
                int existing_tone = vi_telex_extract_tone(cps, n, false);
                cps[i - 1] = vi_telex_vowel_pack(hat_row, t, u);
                if (existing_tone) vi_telex_set_tone(cps, n, existing_tone);
                return vi_telex_replace_word(edit, word_start, cps, n);
            }
            if (r == hat_row) {
                int existing_tone = vi_telex_extract_tone(cps, n, false);
                cps[i - 1] = vi_telex_vowel_pack(plain_row, t, u);
                if (n < 16) cps[n++] = (uint32_t)(unsigned char)key;
                if (existing_tone) vi_telex_set_tone(cps, n, existing_tone);
                return vi_telex_replace_word(edit, word_start, cps, n);
            }
        }
    }

    /* 3. Horn / breve key 'w': uow -> ươ, aw -> ă, ow -> ơ, uw -> ư, standalone w -> ư */
    if (lk == 'w') {
        /* Undo immediate standalone w -> ư back to literal w/W */
        if (was_standalone_w && n >= 1) {
            int r, t; bool u;
            if (vi_telex_vowel_unpack(cps[n - 1], &r, &t, &u) && r == 10 && t == 0) {
                cps[n - 1] = u ? 'W' : 'w';
                return vi_telex_replace_word(edit, word_start, cps, n);
            }
        }
        /* Compound uo/ưo/uơ -> ươ (skip initial 'qu' so quơ never becomes qươ) */
        for (size_t i = 0; i + 1 < n; ++i) {
            if (i == 1 && (cps[0] == 'q' || cps[0] == 'Q')) continue;
            int r0, t0, r1, t1; bool u0, u1;
            if (vi_telex_vowel_unpack(cps[i], &r0, &t0, &u0) &&
                vi_telex_vowel_unpack(cps[i + 1], &r1, &t1, &u1)) {
                if ((r0 == 9 || r0 == 10) && (r1 == 6 || r1 == 8)) {
                    int existing_tone = vi_telex_extract_tone(cps, n, false);
                    if (r0 == 10 && r1 == 8) {
                        /* Undo ươ + w -> uo + w */
                        cps[i]     = vi_telex_vowel_pack(9, t0, u0);
                        cps[i + 1] = vi_telex_vowel_pack(6, t1, u1);
                        if (n < 16) cps[n++] = (uint32_t)(unsigned char)key;
                    } else {
                        cps[i]     = vi_telex_vowel_pack(10, t0, u0);
                        cps[i + 1] = vi_telex_vowel_pack(8, t1, u1);
                    }
                    if (existing_tone) vi_telex_set_tone(cps, n, existing_tone);
                    return vi_telex_replace_word(edit, word_start, cps, n);
                }
            }
        }
        /* Compound ua -> ưa (Vietnamese has ưa: mưa/cửa/chưa, never uă; skip initial 'qu' so quăn works) */
        for (size_t i = 0; i + 1 < n; ++i) {
            if (i == 1 && (cps[0] == 'q' || cps[0] == 'Q')) continue;
            int r0, t0, r1, t1; bool u0, u1;
            if (vi_telex_vowel_unpack(cps[i], &r0, &t0, &u0) &&
                vi_telex_vowel_unpack(cps[i + 1], &r1, &t1, &u1) &&
                (r0 == 9 || r0 == 10) && r1 == 0) {
                int existing_tone = vi_telex_extract_tone(cps, n, false);
                if (r0 == 10) {
                    cps[i] = vi_telex_vowel_pack(9, t0, u0);
                    if (n < 16) cps[n++] = (uint32_t)(unsigned char)key;
                } else {
                    cps[i] = vi_telex_vowel_pack(10, t0, u0);
                }
                if (existing_tone) vi_telex_set_tone(cps, n, existing_tone);
                return vi_telex_replace_word(edit, word_start, cps, n);
            }
        }
        /* Single vowel: a->ă, o->ơ, u->ư (and undo on second w) */
        for (size_t i = n; i > 0; --i) {
            size_t idx = i - 1;
            int r, t; bool u;
            if (!vi_telex_vowel_unpack(cps[idx], &r, &t, &u)) continue;
            /* Skip 'u' in 'qu' when followed by another vowel */
            if (idx == 1 && (cps[0] == 'q' || cps[0] == 'Q') && r == 9 && idx + 1 < n) {
                int nr, nt; bool nu;
                if (vi_telex_vowel_unpack(cps[idx + 1], &nr, &nt, &nu)) continue;
            }
            if (r == 0 || r == 6 || r == 9) {
                int target_row = r == 0 ? 1 : r == 6 ? 8 : 10;
                int existing_tone = vi_telex_extract_tone(cps, n, false);
                cps[idx] = vi_telex_vowel_pack(target_row, t, u);
                if (existing_tone) vi_telex_set_tone(cps, n, existing_tone);
                return vi_telex_replace_word(edit, word_start, cps, n);
            }
            if (r == 1 || r == 8 || r == 10) {
                int plain_row = r == 1 ? 0 : r == 8 ? 6 : 9;
                int existing_tone = vi_telex_extract_tone(cps, n, false);
                cps[idx] = vi_telex_vowel_pack(plain_row, t, u);
                if (n < 16) cps[n++] = (uint32_t)(unsigned char)key;
                if (existing_tone) vi_telex_set_tone(cps, n, existing_tone);
                return vi_telex_replace_word(edit, word_start, cps, n);
            }
        }
        /* Standalone w -> ư / W -> Ư */
        uint32_t horn_u = vi_telex_vowel_pack(10, 0, upper_key);
        char enc[4];
        size_t enc_len = vi_telex_encode(horn_u, enc);
        enc[enc_len] = 0;
        if (!ui_text_edit_insert(edit, enc)) return false;
        if (state) { state->standalone_w = true; state->standalone_w_cursor = edit->cursor; }
        return true;
    }

    /* 4. Tone removal key 'z' */
    if (lk == 'z' && n >= 1) {
        int existing = vi_telex_extract_tone(cps, n, false);
        if (existing) {
            vi_telex_extract_tone(cps, n, true);
            return vi_telex_replace_word(edit, word_start, cps, n);
        }
    }

    /* 5. Tone keys: s/f/r/x/j (double-key undoes tone and inserts literal letter) */
    int req_tone = vi_telex_tone_from_key(lk);
    bool trailing_same_key = n >= 1 && (cps[n - 1] == (uint32_t)(unsigned char)lk ||
                                        cps[n - 1] == (uint32_t)(unsigned char)(lk - 'a' + 'A'));
    if (req_tone && !trailing_same_key && n >= 1 && vi_telex_tone_target(cps, n) >= 0) {
        int existing = vi_telex_extract_tone(cps, n, false);
        if (existing == req_tone) {
            vi_telex_extract_tone(cps, n, true);
            if (n < 16) cps[n++] = (uint32_t)(unsigned char)key;
            return vi_telex_replace_word(edit, word_start, cps, n);
        }
        vi_telex_set_tone(cps, n, req_tone);
        return vi_telex_replace_word(edit, word_start, cps, n);
    }

    /* 6. Plain letter append (with automatic tone relocation if word already has a tone) */
    if (n >= 1 && n < 16) {
        int existing = vi_telex_extract_tone(cps, n, false);
        if (existing) {
            cps[n++] = (uint32_t)(unsigned char)key;
            vi_telex_set_tone(cps, n, existing);
            return vi_telex_replace_word(edit, word_start, cps, n);
        }
    }
    char literal[2] = {key, 0};
    return ui_text_edit_insert(edit, literal);
}
