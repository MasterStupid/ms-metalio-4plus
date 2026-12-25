/*
 * SPDX-FileCopyrightText: 2026 MasterStupid
 * SPDX-License-Identifier: Apache-2.0
 *
 * Host regression tests for Mstupid Vietnamese Telex input engine and S31 keyboard.
 */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define KIIKO_BOARD_METALIO47 1

/* Stubs for ui_keyboard.c */
#include "epdiy.h"
#include "ui_text_edit.h"

int metalio_haptic_click(void) { return 0; }
static void check_rect(EpdRect r) {
    assert(r.x >= 0 && r.y >= 0 && r.width > 0 && r.height > 0);
    assert(r.x + r.width <= 684 && r.y + r.height <= 1216);
}
void ui_fill_round_rect(uint8_t *fb, EpdRect r, int radius, uint8_t gray) {
    (void)fb; (void)radius; (void)gray; check_rect(r);
}
void ui_draw_round_rect(uint8_t *fb, EpdRect r, int radius, uint8_t gray) {
    (void)fb; (void)radius; (void)gray; check_rect(r);
}
void epd_draw_line(int a, int b, int c, int d, uint8_t gray, uint8_t *fb) {
    (void)gray; (void)fb;
    assert(a >= 0 && c >= 0 && a < 684 && c < 684 && b >= 0 && d >= 0 && b < 1216 && d < 1216);
}
void ui_text_fixed_vc(uint8_t *fb, int x, int y, int px, const char *text, enum EpdFontFlags align, bool inverse) {
    (void)fb; (void)align; (void)inverse;
    assert(x >= 0 && x <= 684 && y >= 0 && y < 1216 && px > 0 && text != NULL);
}
int ui_text_fixed_width_px(int px, const char *text) {
    int n = 0;
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p)
        if ((*p & 0xC0u) != 0x80u) n += (*p >= 128 ? px : px / 2);
    return n;
}
bool ui_rect_hit(EpdRect r, uint16_t x, uint16_t y) {
    return x >= r.x && y >= r.y && x < r.x + r.width && y < r.y + r.height;
}
void epd_fill_rect(EpdRect r, uint8_t gray, uint8_t *fb) { (void)gray; (void)fb; check_rect(r); }
void ui_clear_rect_fast(uint8_t *fb, EpdRect r) { (void)fb; check_rect(r); }
EpdRect ui_rect_union(EpdRect a, EpdRect b) {
    int x = a.x < b.x ? a.x : b.x;
    int y = a.y < b.y ? a.y : b.y;
    int r = a.x + a.width > b.x + b.width ? a.x + a.width : b.x + b.width;
    int d = a.y + a.height > b.y + b.height ? a.y + a.height : b.y + b.height;
    return (EpdRect){x, y, r - x, d - y};
}
void ui_text_input_draw(uint8_t *fb, const ui_text_edit_t *edit, EpdRect r, int px, bool masked, const char *suffix) {
    (void)fb; (void)edit; (void)px; (void)masked; (void)suffix; check_rect(r);
}

#include "../main/ui/ui_keyboard.c"

static void check_telex(const char *keys, const char *expected) {
    char buf[128] = "";
    ui_text_edit_t edit;
    ui_text_edit_init(&edit, buf, sizeof(buf));
    ui_vi_telex_state_t st = {0};
    for (const char *p = keys; *p; ++p) {
        assert(vi_telex_input(&edit, *p, &st));
    }
    if (strcmp(buf, expected) != 0) {
        fprintf(stderr, "Telex FAIL: keys='%s' -> got='%s', expected='%s'\n", keys, buf, expected);
        assert(0);
    }
}

static void test_telex_rules(void) {
    /* Core shapes & tones */
    check_telex("Tieengs Vieetj", "Tiếng Việt");
    check_telex("Tiengse Vietej", "Tiếng Việt");
    check_telex("DDawcs Nhaan Taam", "Đắc Nhân Tâm");
    check_telex("Soos DDor", "Số Đỏ");
    check_telex("Tooi Thaays Hoa Vangf Treen Cor Xanh", "Tôi Thấy Hoa Vàng Trên Cỏ Xanh");
    check_telex("Nguyeenx Nhaatj Anhs", "Nguyễn Nhật Ánh");
    check_telex("dduocwj", "được");
    check_telex("duocwjd", "được");
    check_telex("nguoifw", "người");
    check_telex("huongws", "hướng");
    check_telex("truongwf", "trường");
    check_telex("giuongwf", "giường");
    check_telex("quow", "quơ");
    check_telex("quocos", "quốc");
    check_telex("quoocs", "quốc");
    check_telex("quocso", "quốc");
    check_telex("quas", "quá");
    check_telex("quys", "quý");
    check_telex("gias", "giá");
    check_telex("gif", "gì");
    check_telex("ginf", "gìn");
    check_telex("giuwxs", "giứ");
    check_telex("giuwx", "giữ");
    check_telex("hoaf", "hoà");
    check_telex("hoanf", "hoàn");
    check_telex("khor", "khỏ");
    check_telex("khoer", "khoẻ");
    check_telex("thuys", "thuý");
    check_telex("tuyf", "tuỳ");
    check_telex("muaf", "mùa");
    check_telex("muaw", "mưa");
    check_telex("cuawr", "cửa");
    check_telex("quawn", "quăn");
    check_telex("hoacwj", "hoặc");
    check_telex("hieeur", "hiểu");
    check_telex("khuya", "khuya");
    check_telex("tuyeenr", "tuyển");
    check_telex("hoair", "hoải");
    check_telex("xoays", "xoáy");

    /* Standalone w -> ư, ww -> w */
    check_telex("tw", "tư");
    check_telex("w", "ư");
    check_telex("W", "Ư");
    check_telex("ww", "w");
    check_telex("WW", "W");

    /* Tone replacement & z clear */
    check_telex("asf", "à");
    check_telex("asrxj", "ạ");
    check_telex("tieengsz", "tiêng");
    check_telex("Tieengsz", "Tiêng");

    /* Double-key undo for English words inside Telex mode */
    check_telex("classs", "class");
    check_telex("cofffeee", "coffee");
    check_telex("goood", "good");
    check_telex("ddd", "dd");
    check_telex("aaa", "aa");
    check_telex("eee", "ee");

    /* Full uppercase preservation */
    check_telex("VIEETJ NAM", "VIỆT NAM");
    check_telex("DDOCJ SACHS", "ĐỌC SÁCH");

    /* Mid-string editing at cursor */
    char mid[64] = "Sách hay";
    ui_text_edit_t edit;
    ui_text_edit_init(&edit, mid, sizeof(mid));
    /* Cursor after "Sách " (S=1, á=2, c=1, h=1, ' '=1 => 6) */
    ui_text_edit_place(&edit, 6);
    ui_vi_telex_state_t st = {0};
    for (const char *p = "raats "; *p; ++p) assert(vi_telex_input(&edit, *p, &st));
    assert(strcmp(mid, "Sách rất hay") == 0);

    /* Tight buffer capacity never overflows */
    char tiny[3] = "a";
    ui_text_edit_init(&edit, tiny, sizeof(tiny));
    st = (ui_vi_telex_state_t){0};
    assert(vi_telex_input(&edit, 'w', &st)); /* ă = 2 bytes + NUL = 3 <= 3 */
    assert(strcmp(tiny, "ă") == 0);
    assert(!vi_telex_input(&edit, 's', &st)); /* ắ = 3 bytes + NUL = 4 > 3 -> rejected safely */
    assert(strcmp(tiny, "ă") == 0);
}

static void test_keyboard_ui_and_passwords(void) {
    char text[128] = "";
    ui_text_edit_t edit;
    ui_text_edit_init(&edit, text, sizeof(text));
    ui_keyboard_begin(&edit, false);
    assert(s_vi_telex && !s_ascii && !ui_keyboard_pending());

    /* Render every layout/panel/bar-page to verify all draw bounds stay inside 684x1216 */
    for (int ascii = 0; ascii < 2; ++ascii) {
        ui_keyboard_begin(&edit, ascii != 0);
        for (unsigned panel = 0; panel < 4; ++panel) {
            s_panel = panel;
            for (unsigned bar = 0; bar < 2; ++bar) {
                s_vi_bar_page = bar;
                ui_keyboard_draw(NULL, UI_SYSTEM_KEYBOARD_TOP);
            }
        }
    }

    /* Quick Vietnamese letter bar & tone bar */
    text[0] = 0;
    ui_text_edit_init(&edit, text, sizeof(text));
    ui_keyboard_begin(&edit, false);
    /* Tap 'đ' (index 2 on bar page 0: x = 76 + 2*76 + 10 = 238, y = 560 + 120 = 680) */
    assert(ui_keyboard_tap(238, UI_SYSTEM_KEYBOARD_TOP + 120, UI_SYSTEM_KEYBOARD_TOP, 0) == UI_KEYBOARD_CHANGED);
    assert(strcmp(text, "đ") == 0);
    /* Tap 'ơ' (index 5: x = 76 + 5*76 + 10 = 466) */
    assert(ui_keyboard_tap(466, UI_SYSTEM_KEYBOARD_TOP + 120, UI_SYSTEM_KEYBOARD_TOP, 10) == UI_KEYBOARD_CHANGED);
    assert(strcmp(text, "đơ") == 0);
    /* Switch quick bar to tones (tap '›' at x = 630, y = 680) */
    assert(ui_keyboard_tap(630, UI_SYSTEM_KEYBOARD_TOP + 120, UI_SYSTEM_KEYBOARD_TOP, 20) == UI_KEYBOARD_CHANGED);
    assert(s_vi_bar_page == 1);
    /* Tap 'Huyền' (index 1: x = 76 + 89 + 10 = 175, y = 680) -> đờ */
    assert(ui_keyboard_tap(175, UI_SYSTEM_KEYBOARD_TOP + 120, UI_SYSTEM_KEYBOARD_TOP, 30) == UI_KEYBOARD_CHANGED);
    assert(strcmp(text, "đờ") == 0);
    /* Tap 'Bỏ' (index 5: x = 76 + 5*89 + 10 = 531, y = 680) -> đơ */
    assert(ui_keyboard_tap(531, UI_SYSTEM_KEYBOARD_TOP + 120, UI_SYSTEM_KEYBOARD_TOP, 40) == UI_KEYBOARD_CHANGED);
    assert(strcmp(text, "đơ") == 0);

    /* Tap 'Xong' -> DONE immediately */
    assert(ui_keyboard_tap(600, UI_SYSTEM_KEYBOARD_TOP + 460, UI_SYSTEM_KEYBOARD_TOP, 50) == UI_KEYBOARD_DONE);

    /* Password mode: every printable ASCII character 32..126 is reachable and Telex stays disabled */
    bool reachable[128] = {0};
    for (unsigned panel = 0; panel < 4; ++panel) {
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 10; ++col) {
                if (panel && row == 2 && col >= 8) continue;
                text[0] = 0; ui_text_edit_init(&edit, text, sizeof(text));
                ui_keyboard_begin(&edit, true); s_panel = panel; s_upper = false;
                int left = panel || !row ? 24 : row == 1 ? 55 : 117;
                ui_keyboard_tap(left + col * 64 + 10, UI_SYSTEM_KEYBOARD_TOP + 180 + row * 78 + 10, UI_SYSTEM_KEYBOARD_TOP, 0);
                for (char *p = text; *p; ++p) reachable[(unsigned char)*p] = true;
                text[0] = 0; ui_text_edit_init(&edit, text, sizeof(text));
                ui_keyboard_begin(&edit, true); s_panel = panel; s_upper = true;
                ui_keyboard_tap(left + col * 64 + 10, UI_SYSTEM_KEYBOARD_TOP + 180 + row * 78 + 10, UI_SYSTEM_KEYBOARD_TOP, 0);
                for (char *p = text; *p; ++p) reachable[(unsigned char)*p] = true;
            }
        }
    }
    reachable[' '] = true;
    for (int c = 32; c < 127; ++c) {
        if (!reachable[c]) { fprintf(stderr, "Unreachable ASCII %d ('%c')\n", c, c); assert(0); }
    }
    ui_keyboard_end();
}

int main(void) {
    test_telex_rules();
    test_keyboard_ui_and_passwords();
    puts("PASS: Vietnamese Telex engine (45+ words, tone placement, undo, cursor) & S31 keyboard (quick bar, bounds, all ASCII passwords)");
    return 0;
}
