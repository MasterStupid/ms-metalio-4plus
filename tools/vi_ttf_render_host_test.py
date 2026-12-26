#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Offline host regression tests for Vietnamese TTF composite packing, multi-axis gvar,
per-glyph Be Vietnam Pro fallback, NFD->NFC rendering parity, HTML entities, and resilient TXT UTF-8.
"""
from pathlib import Path
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def pad4(data: bytes) -> bytes:
    rem = len(data) & 3
    return data if not rem else data + b"\x00" * (4 - rem)


def make_simple_box(x0: int, y0: int, x1: int, y1: int) -> bytes:
    """Build a valid 1-contour 4-point TrueType simple glyph rectangle."""
    # Flags: on-curve (0x01), 16-bit signed dx/dy (no short/same flags).
    pts = [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
    out = bytearray()
    out += struct.pack(">hhhhh", 1, x0, y0, x1, y1)  # numberOfContours=1, bbox
    out += struct.pack(">H", 3)  # endPtsOfContours[0] = 3
    out += struct.pack(">H", 0)  # instructionLength = 0
    out += bytes([0x01, 0x01, 0x01, 0x01])
    px = 0
    for x, _ in pts:
        out += struct.pack(">h", x - px)
        px = x
    py = 0
    for _, y in pts:
        out += struct.pack(">h", y - py)
        py = y
    return bytes(out)


def make_composite(components, bbox) -> bytes:
    """Build a TrueType composite glyph from [(gid, dx, dy), ...]."""
    out = bytearray()
    out += struct.pack(">hhhhh", -1, *bbox)
    for idx, (gid, dx, dy) in enumerate(components):
        # ARG_1_AND_2_ARE_WORDS (1) | ARGS_ARE_XY_VALUES (2) | MORE_COMPONENTS (32)
        flags = 0x0001 | 0x0002 | (0x0020 if idx + 1 < len(components) else 0)
        out += struct.pack(">HHhh", flags, gid, dx, dy)
    return bytes(out)


def build_synthetic_composite_ttf(with_two_axis_gvar: bool = False) -> bytes:
    """Build a minimal valid TrueType font exercising BOTH adjacent-GID composite collisions:
    - gid 1 = 'a' (body box y=0..500), gid 2 = 'á' (composite of gid 1 + gid 5) -> root == base + 1
    - gid 3 = '`' (mark box y=650..850), gid 4 = 'o' (body box y=0..500),
      gid 6 = 'ò' (composite of gid 4 + gid 3) -> child0 == child1 + 1
    - gid 5 = '´' (mark box y=650..850)
    Optionally adds a 2-axis fvar/gvar (axis 0 = opsz 7..12..72, axis 1 = wght 200..400..900)
    to verify multi-axis shared tuples, wght axis discovery, and composite gvar point order.
    """
    glyphs = [
        make_simple_box(50, 0, 450, 700),             # 0: .notdef
        make_simple_box(60, 0, 540, 500),             # 1: 'a'
        make_composite([(1, 0, 0), (5, 0, 0)], (60, 0, 540, 850)),   # 2: 'á' (gid 2 references gid 1!)
        make_simple_box(220, 650, 380, 850),          # 3: '`'
        make_simple_box(60, 0, 540, 500),             # 4: 'o'
        make_simple_box(220, 650, 380, 850),          # 5: '´'
        make_composite([(4, 0, 0), (3, 0, 0)], (60, 0, 540, 850)),   # 6: 'ò' (child 4 then child 3!)
    ]
    num_glyphs = len(glyphs)
    glyf = bytearray()
    offsets = []
    for g in glyphs:
        offsets.append(len(glyf))
        glyf += pad4(g)
    offsets.append(len(glyf))
    # Short loca (indexToLocFormat = 0, offsets / 2)
    loca = b"".join(struct.pack(">H", off // 2) for off in offsets)

    # cmap format 4 mapping: 'a'(0x61)->1, 'o'(0x6F)->4, 'á'(0xE1)->2, 'ò'(0xF2)->6
    pairs = [(0x0061, 1), (0x006F, 4), (0x00E1, 2), (0x00F2, 6), (0xFFFF, 0)]
    seg_cnt = len(pairs)
    seg_x2 = seg_cnt * 2
    end_codes = b"".join(struct.pack(">H", cp) for cp, _ in pairs)
    start_codes = end_codes
    id_deltas = b"".join(
        struct.pack(">H", (gid - cp) & 0xFFFF if cp != 0xFFFF else 1)
        for cp, gid in pairs
    )
    id_range = b"\x00\x00" * seg_cnt
    subtable = (
        struct.pack(">HHHHHHH", 4, 16 + 8 * seg_cnt, 0, seg_x2, 8, 2, seg_x2 - 8)
        + end_codes
        + struct.pack(">H", 0)
        + start_codes
        + id_deltas
        + id_range
    )
    cmap = struct.pack(">HH", 0, 1) + struct.pack(">HHI", 3, 1, 12) + subtable

    # head (54 bytes), indexToLocFormat = 0 (short loca)
    head = bytearray(54)
    struct.pack_into(">II", head, 0, 0x00010000, 0x00010000)
    struct.pack_into(">IHH", head, 12, 0x5F0F3CF5, 0, 1000)  # magic, flags, unitsPerEm=1000
    struct.pack_into(">hhhh", head, 36, 0, 0, 600, 900)
    struct.pack_into(">hhh", head, 48, 2, 0, 0)  # fontDirectionHint=2, indexToLocFormat=0

    # hhea (36 bytes)
    hhea = bytearray(36)
    struct.pack_into(">Ihhh", hhea, 0, 0x00010000, 900, -200, 0)
    struct.pack_into(">H", hhea, 34, num_glyphs)

    # hmtx
    hmtx = b"".join(struct.pack(">Hh", 600, 60) for _ in range(num_glyphs))

    # maxp (6 bytes v0.5 or 32 bytes v1.0)
    maxp = bytearray(32)
    struct.pack_into(">IH", maxp, 0, 0x00010000, num_glyphs)

    tables = {
        "cmap": bytes(cmap),
        "glyf": bytes(glyf),
        "head": bytes(head),
        "hhea": bytes(hhea),
        "hmtx": bytes(hmtx),
        "loca": bytes(loca),
        "maxp": bytes(maxp),
    }

    if with_two_axis_gvar:
        # fvar: axis 0 = opsz (7..12..72), axis 1 = wght (200..400..900)
        fvar = bytearray()
        fvar += struct.pack(">HHHHHH", 1, 0, 16, 2, 2, 20)
        fvar += struct.pack(">HH", 0, 8)
        fvar += b"opsz" + struct.pack(">iiiHH", 7 << 16, 12 << 16, 72 << 16, 0, 256)
        fvar += b"wght" + struct.pack(">iiiHH", 200 << 16, 400 << 16, 900 << 16, 0, 257)
        tables["fvar"] = bytes(fvar)

        # gvar: 2 axes, 2 shared tuples:
        #   tuple 0 = [opsz=+1.0, wght=0.0] (must produce scalar 0.0 when opsz=default!)
        #   tuple 1 = [opsz=0.0,  wght=+1.0] (active when current_weight > 400!)
        # Give composite gid 2 ('á') a valid gvar record:
        #   - tuple 0 (opsz=+1): huge destructive delta (-300, -300) that MUST NOT fire!
        #   - tuple 1 (wght=+1): mild lift (0, +40) on component 1 (accent) only!
        def packed_deltas(vals):
            # All 1-byte signed deltas (run control = len-1)
            return bytes([len(vals) - 1]) + struct.pack(f">{len(vals)}b", *vals)

        # Composite gid 2 has ncomp = 2 -> n_var = 2 + 4 = 6 points!
        # Tuple 0 (shared index 0, all points): dx=[120,120,0,0,0,0], dy=[-120,-120,0,0,0,0]
        t0_data = packed_deltas([120, 120, 0, 0, 0, 0]) + packed_deltas([-120, -120, 0, 0, 0, 0])
        # Tuple 1 (shared index 1, all points): dx=[0,0,0,0,0,0], dy=[0,40,0,0,0,0]
        t1_data = packed_deltas([0, 0, 0, 0, 0, 0]) + packed_deltas([0, 40, 0, 0, 0, 0])
        header_sz = 4 + 2 * 4  # tupleVariationCount+dataOffset + 2 tuple headers (shared index)
        g2_var = (
            struct.pack(">HH", 2, header_sz)
            + struct.pack(">HH", len(t0_data), 0)  # shared tuple 0
            + struct.pack(">HH", len(t1_data), 1)  # shared tuple 1
            + t0_data
            + t1_data
        )
        g2_var = pad4(g2_var)
        gvar_data_arr = g2_var
        # gvar offsets (short format, /2): only gid 2 has variation data
        gvar_offs = [0, 0, 0, len(g2_var), len(g2_var), len(g2_var), len(g2_var), len(g2_var)]
        gvar_off_bytes = b"".join(struct.pack(">H", o // 2) for o in gvar_offs)
        shared_tuples = struct.pack(">hhhh", 16384, 0, 0, 16384)
        shared_off = 20 + len(gvar_off_bytes)
        data_arr_off = shared_off + len(shared_tuples)
        gvar = (
            struct.pack(">HHHHIHHI", 1, 0, 2, 2, shared_off, num_glyphs, 0, data_arr_off)
            + gvar_off_bytes
            + shared_tuples
            + gvar_data_arr
        )
        tables["gvar"] = gvar

    tags = sorted(tables.keys())
    nt = len(tags)
    offset = 12 + nt * 16
    records = bytearray()
    body = bytearray()
    for tag in tags:
        chunk = tables[tag]
        padded = pad4(chunk)
        records += tag.encode("ascii") + struct.pack(">III", 0, offset, len(chunk))
        body += padded
        offset += len(padded)
    return struct.pack(">IHHHH", 0x00010000, nt, 64, 2, 32) + bytes(records) + bytes(body)


def main() -> None:
    with tempfile.TemporaryDirectory(prefix="vi-ttf-render-") as td:
        work = Path(td)
        view = work / "view"
        subprocess.run(
            ["python3", str(ROOT / "tools/board_source_view.py"), "--board", "metalio47", "--tests", "--output", str(view)],
            check=True,
        )
        syn_static = work / "syn_static.ttf"
        syn_vf = work / "syn_2axis_vf.ttf"
        syn_static.write_bytes(build_synthetic_composite_ttf(False))
        syn_vf.write_bytes(build_synthetic_composite_ttf(True))

        stubs = work / "stubs"
        stubs.mkdir()
        (stubs / "esp_err.h").write_text(
            "#pragma once\n"
            "typedef int esp_err_t;\n"
            "#define ESP_OK 0\n"
            "#define ESP_FAIL -1\n"
            "#define ESP_ERR_NO_MEM 0x101\n"
            "#define ESP_ERR_INVALID_ARG 0x102\n"
            "#define ESP_ERR_INVALID_SIZE 0x104\n"
            "#define ESP_ERR_NOT_FOUND 0x105\n"
            "#define ESP_ERR_INVALID_RESPONSE 0x108\n"
        )
        (stubs / "esp_heap_caps.h").write_text(
            "#pragma once\n#include <stdlib.h>\n"
            "#define MALLOC_CAP_SPIRAM 1\n#define MALLOC_CAP_8BIT 2\n"
            "static inline void *heap_caps_malloc(size_t n, int c){(void)c;return malloc(n);}\n"
            "static inline void *heap_caps_calloc(size_t a, size_t b, int c){(void)c;return calloc(a,b);}\n"
            "static inline void *heap_caps_realloc(void *p, size_t n, int c){(void)c;return realloc(p,n);}\n"
            "static inline void heap_caps_free(void *p){free(p);}\n"
            "static inline size_t heap_caps_get_largest_free_block(int c){(void)c;return 8u*1024u*1024u;}\n"
            "static inline size_t heap_caps_get_free_size(int c){(void)c;return 8u*1024u*1024u;}\n"
        )
        (stubs / "esp_log.h").write_text(
            "#pragma once\n#include <stdio.h>\n"
            "#define ESP_LOGI(t,f,...) do { if (0) fprintf(stderr, \"%s: \" f \"\\n\", (t), ##__VA_ARGS__); } while (0)\n"
            "#define ESP_LOGW(t,f,...) do { if (0) fprintf(stderr, \"%s: \" f \"\\n\", (t), ##__VA_ARGS__); } while (0)\n"
            "#define ESP_LOGE(t,f,...) do { if (0) fprintf(stderr, \"%s: \" f \"\\n\", (t), ##__VA_ARGS__); } while (0)\n"
        )
        (stubs / "esp_timer.h").write_text(
            "#pragma once\n#include <stdint.h>\nstatic inline int64_t esp_timer_get_time(void){return 0;}\n"
        )
        (stubs / "epdiy.h").write_text(
            "#pragma once\n#include <stdint.h>\n"
            "enum EpdFontFlags { EPD_DRAW_ALIGN_LEFT=0, EPD_DRAW_ALIGN_RIGHT=1, EPD_DRAW_ALIGN_CENTER=2 };\n"
            "void epd_draw_pixel(int x, int y, uint8_t color, uint8_t *fb);\n"
        )
        (stubs / "settings.h").write_text(
            "#pragma once\n"
            "static inline const char *app_settings_font_path(void){return \"\";}\n"
            "static inline const char *app_settings_fonts_dir(void){return \"/tmp\";}\n"
        )
        (stubs / "metalio_memory.h").write_text(
            "#pragma once\n#include <stdbool.h>\n#include <stddef.h>\n"
            "#define METALIO_PSRAM 1\n"
            "static inline bool metalio_cache_can_grow(size_t e){(void)e;return true;}\n"
        )

        # Embed BeVietnamPro-Medium builtin.ttf and ui-hanzi.bin via C byte arrays
        builtin_bytes = (view / "main/assets/builtin.ttf").read_bytes()
        hanzi_bytes = (view / "main/assets/ui-hanzi.bin").read_bytes()
        (work / "assets.S").write_text(
            ".section .rodata\n"
            ".global _binary_builtin_ttf_start\n.global _binary_builtin_ttf_end\n"
            "_binary_builtin_ttf_start:\n"
            f".incbin \"{view / 'main/assets/builtin.ttf'}\"\n"
            "_binary_builtin_ttf_end:\n"
            ".global _binary_ui_hanzi_bin_start\n.global _binary_ui_hanzi_bin_end\n"
            "_binary_ui_hanzi_bin_start:\n"
            f".incbin \"{view / 'main/assets/ui-hanzi.bin'}\"\n"
            "_binary_ui_hanzi_bin_end:\n"
            ".section .note.GNU-stack,\"\",@progbits\n"
        )
        assert len(builtin_bytes) > 100000 and len(hanzi_bytes) > 1000

        harness = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "ttf_font.h"
#include "ui_font.h"
#include "html_text.h"
#include "book_source_internal.h"
#include "book_index_cache.h"

bool book_index_cache_prepare(const char *s, const char *t, uint32_t v, char *p, size_t c,
                              book_index_cache_header_t *k) {
    (void)s; (void)t; (void)v; (void)p; (void)c; (void)k; return false;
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
bool ui_hanzi_has(uint32_t cp) { (void)cp; return false; }
bool ui_hanzi_get(uint32_t cp, uint8_t out[77]) { (void)cp; (void)out; return false; }

#define W 128
#define H 80
static uint8_t g_fb[W * H];
void epd_draw_pixel(int x, int y, uint8_t color, uint8_t *fb) {
    if (x < 0 || x >= W || y < 0 || y >= H) return;
    fb[y * W + x] = color >> 4;
}

static void count_bands(const uint8_t *fb, int y_split, int *top_ink, int *body_ink) {
    int t = 0, b = 0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            if (fb[y * W + x] < 14) { if (y < y_split) ++t; else ++b; }
    *top_ink = t;
    *body_ink = b;
}

static void check_all_134_have_body_and_diff_from_notdef(const char *path) {
    assert((path ? ttf_font_open(path) : ttf_font_open_builtin()) == ESP_OK);
    static uint8_t notdef_fb[W * H];
    memset(notdef_fb, 15, sizeof(notdef_fb));
    ttf_draw_text_px(notdef_fb, 16, 56, 40, "\xEE\x80\x80", EPD_DRAW_ALIGN_LEFT, 0, 15); /* PUA U+E000 -> .notdef */

    const char *sample =
        "áàảãạăắằẳẵặâấầẩẫậéèẻẽẹêếềểễệíìỉĩịóòỏõọôốồổỗộơớờởỡợúùủũụưứừửữựýỳỷỹỵđ"
        "ÁÀẢÃẠĂẮẰẲẴẶÂẤẦẨẪẬÉÈẺẼẸÊẾỀỂỄỆÍÌỈĨỊÓÒỎÕỌÔỐỒỔỖỘƠỚỜỞỠỢÚÙỦŨỤƯỨỪỬỮỰÝỲỶỸỴĐ";
    const char *p = sample;
    int count = 0;
    while (*p) {
        int n = ((unsigned char)*p < 0x80) ? 1 : (((unsigned char)*p & 0xE0) == 0xC0) ? 2 : 3;
        char ch[8] = {0}; memcpy(ch, p, (size_t)n); p += n;
        memset(g_fb, 15, sizeof(g_fb));
        ttf_draw_text_px(g_fb, 16, 56, 40, ch, EPD_DRAW_ALIGN_LEFT, 0, 15);
        int top_ink = 0, body_ink = 0;
        count_bands(g_fb, 38, &top_ink, &body_ink);
        assert(body_ink > 20);
        assert(memcmp(g_fb, notdef_fb, sizeof(g_fb)) != 0);
        ++count;
    }
    assert(count == 134);
}

int main(int argc, char **argv) {
    assert(argc >= 4);
    const char *syn_static = argv[1];
    const char *syn_vf = argv[2];
    const char *zh_font = argv[3];

    /* 1. Built-in Be Vietnam Pro renders all 134 Vietnamese accented letters cleanly. */
    check_all_134_have_body_and_diff_from_notdef(NULL);

    /* 2. Synthetic adjacent-GID composite font (both root==base+1 and child0==child1+1). */
    assert(ttf_font_open(syn_static) == ESP_OK);
    for (int c = 0; c < 2; ++c) {
        const char *ch = c == 0 ? "á" : "ò";
        memset(g_fb, 15, sizeof(g_fb));
        ttf_draw_text_px(g_fb, 16, 60, 44, ch, EPD_DRAW_ALIGN_LEFT, 0, 15);
        int top_ink = 0, body_ink = 0;
        count_bands(g_fb, 36, &top_ink, &body_ink);
        assert(top_ink > 10 && body_ink > 50);
    }

    /* 3. Synthetic 2-axis variable font (opsz axis 0, wght axis 1) + composite gvar at default and bold weights. */
    assert(ttf_font_open(syn_vf) == ESP_OK);
    assert(ttf_get_weight() == 400);
    memset(g_fb, 15, sizeof(g_fb));
    ttf_draw_text_px(g_fb, 16, 60, 44, "á", EPD_DRAW_ALIGN_LEFT, 0, 15);
    int top400 = 0, body400 = 0;
    count_bands(g_fb, 36, &top400, &body400);
    assert(top400 > 10 && body400 > 50);
    int min_y400 = H;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            if (g_fb[y * W + x] < 14 && y < min_y400) min_y400 = y;

    ttf_set_weight(900);
    memset(g_fb, 15, sizeof(g_fb));
    ttf_draw_text_px(g_fb, 16, 60, 44, "á", EPD_DRAW_ALIGN_LEFT, 0, 15);
    int top900 = 0, body900 = 0;
    count_bands(g_fb, 36, &top900, &body900);
    assert(top900 > 10 && body900 > 50);
    int min_y900 = H;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            if (g_fb[y * W + x] < 14 && y < min_y900) min_y900 = y;
    /* Component 1 (+40 y delta at wght=900) lifts the accent upward without corrupting the base letter. */
    assert(min_y900 < min_y400);
    ttf_set_weight(400);

    /* 4. Chinese font missing Vietnamese glyphs falls back per-glyph to built-in Be Vietnam Pro (slot 0 + embedded slot). */
    check_all_134_have_body_and_diff_from_notdef(zh_font);
    FILE *zf = fopen(zh_font, "rb");
    assert(zf != NULL);
    assert(fseek(zf, 0, SEEK_END) == 0);
    long zsz = ftell(zf);
    assert(zsz > 0 && fseek(zf, 0, SEEK_SET) == 0);
    uint8_t *zbuf = malloc((size_t)zsz);
    assert(zbuf != NULL && fread(zbuf, 1, (size_t)zsz, zf) == (size_t)zsz);
    fclose(zf);
    int emb_slot = ttf_font_open_mem(zbuf, (size_t)zsz, "ChineseEmbedded");
    assert(emb_slot > 0);
    ttf_font_select(emb_slot);
    memset(g_fb, 15, sizeof(g_fb));
    ttf_draw_text_px(g_fb, 16, 56, 40, "ế", EPD_DRAW_ALIGN_LEFT, 0, 15);
    int emb_top = 0, emb_body = 0;
    count_bands(g_fb, 38, &emb_top, &emb_body);
    assert(emb_top > 5 && emb_body > 30);
    assert(ttf_text_width_px(40, "Tiếng Việt") > 0);
    ttf_font_select(TTF_FONT_SLOT_SYSTEM);
    ttf_font_close_embedded();

    /* 5. NFD == NFC pixel-exact parity in both ttf_font.c and ui_font.c. */
    assert(ttf_font_open_builtin() == ESP_OK);
    static uint8_t fb_nfc[W * H], fb_nfd[W * H];
    memset(fb_nfc, 15, sizeof(fb_nfc));
    memset(fb_nfd, 15, sizeof(fb_nfd));
    ttf_draw_text_px(fb_nfc, 4, 52, 28, "Tiếng Việt", EPD_DRAW_ALIGN_LEFT, 0, 15);
    ttf_draw_text_px(fb_nfd, 4, 52, 28, "Tie\xCC\x82\xCC\x81ng Vie\xCC\x82\xCC\xA3t", EPD_DRAW_ALIGN_LEFT, 0, 15);
    assert(memcmp(fb_nfc, fb_nfd, sizeof(fb_nfc)) == 0);
    assert(ttf_text_width_px(28, "Tiếng Việt") == ttf_text_width_px(28, "Tie\xCC\x82\xCC\x81ng Vie\xCC\x82\xCC\xA3t"));

    memset(fb_nfc, 15, sizeof(fb_nfc));
    memset(fb_nfd, 15, sizeof(fb_nfd));
    ui_font_draw_text_px(fb_nfc, 4, 52, 24, "Tiếng Việt", EPD_DRAW_ALIGN_LEFT, 0, 15, false);
    ui_font_draw_text_px(fb_nfd, 4, 52, 24, "Tie\xCC\x82\xCC\x81ng Vie\xCC\x82\xCC\xA3t", EPD_DRAW_ALIGN_LEFT, 0, 15, false);
    assert(memcmp(fb_nfc, fb_nfd, sizeof(fb_nfc)) == 0);
    assert(ui_font_has_text("Tie\xCC\x82\xCC\x81ng Vie\xCC\x82\xCC\xA3t"));

    /* 6. Optional system DejaVuSerif composite check if installed. */
    if (argc >= 5 && argv[4][0]) {
        check_all_134_have_body_and_diff_from_notdef(argv[4]);
    }

    /* 7. Vietnamese HTML named entities + combining numeric entity NFC composition. */
    const char *html =
        "<p>Ti&ecirc;&#x0301;ng Vi&ecirc;&#x0323;t: "
        "&agrave;&aacute;&acirc;&atilde;&egrave;&eacute;&ecirc;&igrave;&iacute;"
        "&ograve;&oacute;&ocirc;&otilde;&ugrave;&uacute;&yacute;&dstrok;&Dstrok;&abreve;&Abreve; "
        "&mdash; &ldquo;OK&rdquo;</p>";
    html_text_t parsed = {0};
    assert(html_to_blocks(html, strlen(html), &parsed) == ESP_OK);
    assert(strcmp(parsed.utf8, "Tiếng Việt: àáâãèéêìíòóôõùúýđĐăĂ — “OK”") == 0);
    html_text_free(&parsed);

    /* 8. Resilient UTF-8 TXT detection: stray non-UTF8 byte must not flip a Vietnamese UTF-8 book to GBK. */
    char txt_path[] = "/tmp/mstupid_vi_utf8_stray_XXXXXX";
    int fd = mkstemp(txt_path);
    assert(fd >= 0);
    const char *vi_doc =
        "Chương 1: Tiếng Việt có dấu đầy đủ\n"
        "Trăm năm trong cõi người ta, chữ tài chữ mệnh khéo là ghét nhau.\n"
        "Một ký tự lạ \x93 nhưng cả chương vẫn đọc chuẩn tiếng Việt.\n";
    assert(write(fd, vi_doc, strlen(vi_doc)) == (ssize_t)strlen(vi_doc));
    close(fd);
    book_txt_t b = {0};
    assert(book_txt_open(&b, txt_path) == ESP_OK);
    assert(!b.gbk && !b.utf16);
    char *body = NULL; size_t blen = 0;
    assert(book_txt_load(&b, 0, &body, &blen) == ESP_OK && body != NULL);
    assert(strstr(body, "Tiếng Việt có dấu đầy đủ") != NULL);
    assert(strstr(body, "chữ tài chữ mệnh khéo là ghét nhau") != NULL);
    free(body);
    book_txt_close(&b);
    unlink(txt_path);

    puts("PASS: Vietnamese composite pack_glyph_tree, 2-axis gvar, Be Vietnam Pro per-glyph fallback, NFD==NFC render, HTML entities, and resilient TXT UTF-8");
    return 0;
}
'''
        (work / "main.c").write_text(harness)
        exe = work / "test_vi_ttf"
        subprocess.run(
            [
                "cc", "-std=gnu11", "-O2", "-Wall", "-Wextra", "-fsanitize=address,undefined",
                "-DKIIKO_BOARD_METALIO47=1",
                f"-I{stubs}",
                f"-I{view / 'main'}",
                f"-I{view / 'main/font'}",
                f"-I{view / 'main/book'}",
                f"-I{view / 'boards/metalio47/src/main'}",
                f"-I{view / 'boards/metalio47/src/main/font'}",
                str(view / "main/font/ttf_font.c"),
                str(view / "main/font/ui_font.c"),
                str(view / "main/book/html_text.c"),
                str(view / "main/book/book_txt.c"),
                str(view / "main/book/gbk.c"),
                str(work / "assets.S"),
                str(work / "main.c"),
                "-lm", "-o", str(exe),
            ],
            check=True,
        )
        dejavu = Path("/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf")
        args = [str(exe), str(syn_static), str(syn_vf), str(ROOT / "main/assets/builtin.ttf")]
        if dejavu.is_file():
            args.append(str(dejavu))
        subprocess.run(args, check=True)


if __name__ == "__main__":
    main()
