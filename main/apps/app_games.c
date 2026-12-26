/*
 * SPDX-FileCopyrightText: 2026 MasterStupid
 * SPDX-License-Identifier: Apache-2.0
 *
 * Offline E-Ink Game Suite for Metalio E-Ink 4 Plus (ESP32-S31):
 *   1. 2048 (swipe / buttons, NVS high score, 1-step Undo)
 *   2. Sudoku (3 difficulties, conflict highlight, Hint, keypad)
 *   3. Cờ Caro 13x13 vs Tactical AI (5-in-a-row win highlight, Undo)
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "app_registry.h"
#include "epdiy.h"
#include "esp_timer.h"
#include "nvs.h"
#include "ui_gesture.h"
#include "ui_kit.h"
#include "ui_menu.h"
#include "ui_nav.h"
#include "game_engines.h"

#if KIIKO_BOARD_METALIO47

#define GAME_NVS_NS "mstupid_gm"

typedef enum {
    GAME_VIEW_HUB = 0,
    GAME_VIEW_2048 = 1,
    GAME_VIEW_SUDOKU = 2,
    GAME_VIEW_CARO = 3,
} game_view_t;

static game_view_t s_view = GAME_VIEW_HUB;
static game2048_t s_2048;
static game_sudoku_t s_sudoku;
static game_caro_t s_caro;
static bool s_2048_ready = false;
static bool s_sudoku_ready = false;
static bool s_caro_ready = false;
static uint32_t s_best_2048 = 0;

static void load_best_score(void) {
    nvs_handle_t h;
    if (nvs_open(GAME_NVS_NS, NVS_READONLY, &h) != ESP_OK) return;
    uint32_t v = 0;
    if (nvs_get_u32(h, "best2048", &v) == ESP_OK) s_best_2048 = v;
    nvs_close(h);
}

static void save_best_score(uint32_t best) {
    if (best <= s_best_2048) return;
    s_best_2048 = best;
    nvs_handle_t h;
    if (nvs_open(GAME_NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    if (nvs_set_u32(h, "best2048", best) == ESP_OK) (void)nvs_commit(h);
    nvs_close(h);
}

static uint32_t seed_now(void) {
    return (uint32_t)(esp_timer_get_time() ^ 0xA5A55A5Au);
}

static void draw_game_header(uint8_t *fb, const char *title, const char *right_btn) {
    ui_nav_status(fb);
    ui_nav_back(fb, 36, 78);
    ui_text(fb, 114, 91, 38, title, EPD_DRAW_ALIGN_LEFT, false);
    if (right_btn) {
        EpdRect btn = {496, 88, 152, 48};
        ui_fill_round_rect(fb, btn, 22, 0xe8);
        ui_draw_control_frame(fb, btn, 22, 0x50);
        ui_text_box(fb, btn, 19, right_btn, EPD_DRAW_ALIGN_CENTER, false);
    }
}

/* ---- Hub Screen ---- */
static void draw_hub_thumb(uint8_t *fb, EpdRect box, int kind) {
    ui_fill_round_rect(fb, box, 18, 0xe8);
    ui_draw_control_frame(fb, box, 18, 0x50);
    if (kind == 0) {
        /* 2048 mini 2x2 grid */
        const char *nums[4] = {"2", "4", "8", "16"};
        const uint8_t shades[4] = {0xf8, 0xe0, 0xb8, UI_GRAY_BLACK};
        for (int i = 0; i < 4; ++i) {
            EpdRect c = {box.x + 12 + (i % 2) * 52, box.y + 12 + (i / 2) * 52, 46, 46};
            ui_fill_round_rect(fb, c, 8, shades[i]);
            ui_draw_round_rect(fb, c, 8, 0x40);
            ui_text_box(fb, c, 20, nums[i], EPD_DRAW_ALIGN_CENTER, i == 3);
        }
    } else if (kind == 1) {
        /* Sudoku 3x3 grid */
        EpdRect g = {box.x + 16, box.y + 16, 92, 92};
        ui_fill_rect_fast(g, UI_GRAY_WHITE, fb);
        epd_draw_rect(g, UI_GRAY_BLACK, fb);
        for (int i = 1; i <= 2; ++i) {
            ui_fill_rect_fast((EpdRect){g.x + i * 31, g.y, 1, 92}, 0x60, fb);
            ui_fill_rect_fast((EpdRect){g.x, g.y + i * 31, 92, 1}, 0x60, fb);
        }
        ui_text_box(fb, (EpdRect){g.x, g.y, 31, 31}, 20, "5", EPD_DRAW_ALIGN_CENTER, false);
        ui_text_box(fb, (EpdRect){g.x + 31, g.y + 31, 31, 31}, 20, "9", EPD_DRAW_ALIGN_CENTER, false);
        ui_text_box(fb, (EpdRect){g.x + 62, g.y + 62, 30, 30}, 20, "1", EPD_DRAW_ALIGN_CENTER, false);
    } else {
        /* Caro X/O mini grid */
        EpdRect g = {box.x + 16, box.y + 16, 92, 92};
        ui_fill_rect_fast(g, UI_GRAY_WHITE, fb);
        epd_draw_rect(g, UI_GRAY_BLACK, fb);
        ui_fill_rect_fast((EpdRect){g.x + 46, g.y, 1, 92}, 0x60, fb);
        ui_fill_rect_fast((EpdRect){g.x, g.y + 46, 92, 1}, 0x60, fb);
        epd_draw_line(g.x + 12, g.y + 12, g.x + 34, g.y + 34, UI_GRAY_BLACK, fb);
        epd_draw_line(g.x + 34, g.y + 12, g.x + 12, g.y + 34, UI_GRAY_BLACK, fb);
        epd_draw_circle(g.x + 69, g.y + 69, 12, UI_GRAY_BLACK, fb);
        epd_draw_circle(g.x + 69, g.y + 69, 11, UI_GRAY_BLACK, fb);
    }
}

static void render_hub(uint8_t *fb) {
    draw_game_header(fb, "Kho Game E-Ink", NULL);
    ui_text_box(fb, (EpdRect){36, 166, 612, 36}, 21,
                "Trò chơi trí tuệ tối ưu hiển thị giấy điện tử, chơi hoàn toàn ngoại tuyến",
                EPD_DRAW_ALIGN_LEFT, false);

    char sub2048[64];
    snprintf(sub2048, sizeof(sub2048), "Kỷ lục hiện tại: %lu điểm · Vuốt 4 hướng", (unsigned long)s_best_2048);
    const char *titles[3] = {"2048 Cổ điển", "Sudoku 9x9", "Cờ Caro AI (13x13)"};
    const char *descs[3] = {
        sub2048,
        "3 cấp độ Dễ / Vừa / Khó · Cảnh báo trùng số và gợi ý",
        "Đấu máy thông minh công thủ 5 ô liên tiếp · Có Hoàn tác"
    };
    for (int i = 0; i < 3; ++i) {
        EpdRect card = {36, 224 + i * 246, 612, 222};
        ui_fill_round_rect(fb, card, 26, UI_GRAY_WHITE);
        ui_draw_control_frame(fb, card, 26, 0x40);
        draw_hub_thumb(fb, (EpdRect){card.x + 24, card.y + 48, 124, 124}, i);
        ui_text_box(fb, (EpdRect){card.x + 174, card.y + 34, 412, 44}, 30, titles[i], EPD_DRAW_ALIGN_LEFT, false);
        ui_text_box(fb, (EpdRect){card.x + 174, card.y + 84, 412, 44}, 19, descs[i], EPD_DRAW_ALIGN_LEFT, false);
        EpdRect play = {card.x + 174, card.y + 144, 196, 52};
        ui_fill_round_rect(fb, play, 24, UI_GRAY_BLACK);
        ui_text_box(fb, play, 21, "Chơi ngay", EPD_DRAW_ALIGN_CENTER, true);
    }

    EpdRect home_btn = {36, 1114, 612, 68};
    ui_fill_round_rect(fb, home_btn, 22, UI_GRAY_BLACK);
    ui_text_box(fb, home_btn, 24, "Về Trang chủ", EPD_DRAW_ALIGN_CENTER, true);
}

/* ---- 2048 Screen ---- */
static uint8_t tile_shade_2048(uint16_t v) {
    if (!v) return 0xe4;
    if (v <= 4) return 0xf8;
    if (v <= 16) return 0xdc;
    if (v <= 64) return 0xb4;
    if (v <= 256) return 0x78;
    if (v <= 1024) return 0x40;
    return UI_GRAY_BLACK;
}

static void render_2048(uint8_t *fb) {
    draw_game_header(fb, "2048", "Chơi mới");
    char b1[48], b2[48];
    snprintf(b1, sizeof(b1), "Điểm: %lu", (unsigned long)s_2048.score);
    snprintf(b2, sizeof(b2), "Kỷ lục: %lu", (unsigned long)s_2048.best);
    EpdRect sc1 = {36, 174, 296, 68}, sc2 = {352, 174, 296, 68};
    ui_fill_round_rect(fb, sc1, 18, 0xf2); ui_draw_control_frame(fb, sc1, 18, 0x60);
    ui_fill_round_rect(fb, sc2, 18, 0xf2); ui_draw_control_frame(fb, sc2, 18, 0x60);
    ui_text_box(fb, sc1, 25, b1, EPD_DRAW_ALIGN_CENTER, false);
    ui_text_box(fb, sc2, 25, b2, EPD_DRAW_ALIGN_CENTER, false);

    /* 4x4 board: 596x596 centered at x=44, y=268 */
    EpdRect board = {44, 268, 596, 596};
    ui_fill_round_rect(fb, board, 22, 0xc8);
    ui_draw_control_frame(fb, board, 22, 0x40);
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            uint16_t v = s_2048.board[r * 4 + c];
            EpdRect cell = {board.x + 14 + c * 144, board.y + 14 + r * 144, 134, 134};
            uint8_t bg = tile_shade_2048(v);
            bool inv = (v >= 128);
            ui_fill_round_rect(fb, cell, 16, bg);
            ui_draw_control_frame(fb, cell, 16, v ? 0x40 : 0x98);
            if (v) {
                char num[12]; snprintf(num, sizeof(num), "%u", (unsigned)v);
                int px = v >= 1000 ? 36 : v >= 100 ? 44 : 52;
                ui_text_box(fb, cell, px, num, EPD_DRAW_ALIGN_CENTER, inv);
            }
        }
    }

    const char *msg = s_2048.over ? "Hết nước đi! Nhấn Chơi mới hoặc Hoàn tác."
                    : s_2048.won  ? "Xuất sắc! Bạn đã đạt ô 2048 — tiếp tục ghi kỷ lục!"
                                  : "Vuốt Lên / Xuống / Trái / Phải trên bàn cờ để ghép ô";
    ui_text_box(fb, (EpdRect){36, 886, 612, 42}, 20, msg, EPD_DRAW_ALIGN_CENTER, false);

    /* D-pad helper buttons + Undo */
    const char *dpad[4] = {"Trái", "Lên", "Xuống", "Phải"};
    for (int i = 0; i < 4; ++i) {
        EpdRect btn = {36 + i * 156, 948, 144, 68};
        ui_fill_round_rect(fb, btn, 18, 0xee);
        ui_draw_control_frame(fb, btn, 18, 0x50);
        ui_text_box(fb, btn, 22, dpad[i], EPD_DRAW_ALIGN_CENTER, false);
    }

    EpdRect undo_b = {36, 1114, 296, 68}, hub_b = {352, 1114, 296, 68};
    ui_fill_round_rect(fb, undo_b, 20, s_2048.can_undo ? 0xe0 : 0xf4);
    ui_draw_control_frame(fb, undo_b, 20, s_2048.can_undo ? 0x30 : 0xa0);
    ui_text_box(fb, undo_b, 23, "Hoàn tác", EPD_DRAW_ALIGN_CENTER, false);
    ui_fill_round_rect(fb, hub_b, 20, UI_GRAY_BLACK);
    ui_text_box(fb, hub_b, 23, "Kho Game", EPD_DRAW_ALIGN_CENTER, true);
}

/* ---- Sudoku Screen ---- */
static void render_sudoku(uint8_t *fb) {
    static const char *const k_diff[3] = {"Dễ", "Vừa", "Khó"};
    char hdr[48];
    snprintf(hdr, sizeof(hdr), "Sudoku · %s", k_diff[s_sudoku.difficulty % 3]);
    draw_game_header(fb, hdr, "Ván mới");

    /* Difficulty selector pills */
    for (int i = 0; i < 3; ++i) {
        EpdRect p = {36 + i * 144, 168, 132, 46};
        bool sel = (i == s_sudoku.difficulty);
        ui_fill_round_rect(fb, p, 16, sel ? UI_GRAY_BLACK : 0xee);
        ui_draw_control_frame(fb, p, 16, sel ? UI_GRAY_BLACK : 0x70);
        ui_text_box(fb, p, 20, k_diff[i], EPD_DRAW_ALIGN_CENTER, sel);
    }
    EpdRect hint_btn = {496, 168, 152, 46};
    ui_fill_round_rect(fb, hint_btn, 16, 0xe4);
    ui_draw_control_frame(fb, hint_btn, 16, 0x40);
    ui_text_box(fb, hint_btn, 20, "Gợi ý ô này", EPD_DRAW_ALIGN_CENTER, false);

    /* 9x9 board: cell=66px => 594x594 at x=45, y=232 */
    const int bx = 45, by = 232, cell_sz = 66, bsz = cell_sz * 9;
    ui_fill_rect_fast((EpdRect){bx, by, bsz, bsz}, UI_GRAY_WHITE, fb);
    for (int r = 0; r < 9; ++r) {
        for (int c = 0; c < 9; ++c) {
            EpdRect cell = {bx + c * cell_sz, by + r * cell_sz, cell_sz, cell_sz};
            bool is_sel = (r == s_sudoku.sel_r && c == s_sudoku.sel_c);
            bool fixed = s_sudoku.fixed[r * 9 + c] != 0;
            bool bad = sudoku_has_conflict(&s_sudoku, r, c);
            uint8_t bg = is_sel ? UI_GRAY_BLACK : (fixed ? 0xe8 : UI_GRAY_WHITE);
            ui_fill_rect_fast(cell, bg, fb);
            uint8_t v = s_sudoku.cur[r * 9 + c];
            if (v) {
                char ch[4]; snprintf(ch, sizeof(ch), "%u", (unsigned)v);
                ui_text_box(fb, cell, fixed ? 32 : 30, ch, EPD_DRAW_ALIGN_CENTER, is_sel);
                if (bad) {
                    /* Corner conflict marker */
                    ui_fill_rect_fast((EpdRect){cell.x + cell_sz - 12, cell.y + 4, 8, 8},
                                      is_sel ? UI_GRAY_WHITE : UI_GRAY_BLACK, fb);
                }
            }
        }
    }
    /* Thin + thick 3x3 borders */
    for (int i = 0; i <= 9; ++i) {
        int thick = (i % 3 == 0) ? 3 : 1;
        uint8_t ink = (i % 3 == 0) ? UI_GRAY_BLACK : 0x80;
        ui_fill_rect_fast((EpdRect){bx + i * cell_sz - thick / 2, by, thick, bsz + 1}, ink, fb);
        ui_fill_rect_fast((EpdRect){bx, by + i * cell_sz - thick / 2, bsz + 1, thick}, ink, fb);
    }

    const char *status = s_sudoku.solved
        ? "Chúc mừng! Bạn đã hoàn thành bảng Sudoku chính xác!"
        : "Chạm ô trống rồi chọn số 1-9 bên dưới (chấm đen góc = trùng số)";
    ui_text_box(fb, (EpdRect){36, 842, 612, 36}, 19, status, EPD_DRAW_ALIGN_CENTER, false);

    /* 2-row keypad: 1..5 on row 0, 6..9 + Xóa on row 1 */
    for (int i = 0; i < 10; ++i) {
        int row = i / 5, col = i % 5;
        EpdRect k = {36 + col * 124, 892 + row * 82, 116, 70};
        bool is_clear = (i == 9);
        ui_fill_round_rect(fb, k, 16, is_clear ? 0xdc : 0xf4);
        ui_draw_control_frame(fb, k, 16, 0x50);
        char lbl[8];
        if (is_clear) snprintf(lbl, sizeof(lbl), "Xóa");
        else snprintf(lbl, sizeof(lbl), "%d", i + 1);
        ui_text_box(fb, k, is_clear ? 22 : 30, lbl, EPD_DRAW_ALIGN_CENTER, false);
    }

    EpdRect hub_b = {36, 1114, 612, 68};
    ui_fill_round_rect(fb, hub_b, 22, UI_GRAY_BLACK);
    ui_text_box(fb, hub_b, 24, "Về Kho Game", EPD_DRAW_ALIGN_CENTER, true);
}

/* ---- Cờ Caro 13x13 Screen ---- */
static void draw_caro_x(uint8_t *fb, int cx, int cy, int r, uint8_t ink) {
    for (int t = -1; t <= 1; ++t) {
        epd_draw_line(cx - r + t, cy - r, cx + r + t, cy + r, ink, fb);
        epd_draw_line(cx + r + t, cy - r, cx - r + t, cy + r, ink, fb);
    }
}

static void draw_caro_o(uint8_t *fb, int cx, int cy, int r, uint8_t ink) {
    epd_draw_circle(cx, cy, r, ink, fb);
    epd_draw_circle(cx, cy, r - 1, ink, fb);
    epd_draw_circle(cx, cy, r - 2, ink, fb);
}

static void render_caro(uint8_t *fb) {
    draw_game_header(fb, "Cờ Caro AI", "Ván mới");
    char info[96];
    if (s_caro.winner == 1) snprintf(info, sizeof(info), "Bạn (X) đã thắng sau %u nước!", (unsigned)s_caro.move_count);
    else if (s_caro.winner == 2) snprintf(info, sizeof(info), "Máy (O) đã thắng! Nhấn Ván mới để phục thù.");
    else if (s_caro.winner == 3) snprintf(info, sizeof(info), "Ván cờ hòa!");
    else snprintf(info, sizeof(info), "Lượt của bạn (X) · Chạm ô trống để đánh · Nước thứ %u", (unsigned)s_caro.move_count + 1);
    EpdRect bar = {36, 168, 612, 54};
    ui_fill_round_rect(fb, bar, 16, s_caro.winner ? UI_GRAY_BLACK : 0xf2);
    ui_draw_control_frame(fb, bar, 16, 0x50);
    ui_text_box(fb, (EpdRect){bar.x + 12, bar.y + 6, bar.width - 24, bar.height - 12},
                20, info, EPD_DRAW_ALIGN_CENTER, s_caro.winner != 0);

    /* 13x13 board: cell=46px => 598x598 at x=43, y=244 */
    const int bx = 43, by = 244, csz = 46, bsz = csz * CARO_N;
    ui_fill_rect_fast((EpdRect){bx, by, bsz, bsz}, UI_GRAY_WHITE, fb);

    /* Highlight winning 5 cells if game won */
    if (s_caro.winner == 1 || s_caro.winner == 2) {
        for (int i = 0; i < 5; ++i) {
            EpdRect wc = {bx + s_caro.win_c[i] * csz + 1, by + s_caro.win_r[i] * csz + 1, csz - 2, csz - 2};
            ui_fill_rect_fast(wc, 0xc8, fb);
        }
    } else if (s_caro.last_r >= 0 && s_caro.last_c >= 0) {
        EpdRect lc = {bx + s_caro.last_c * csz + 2, by + s_caro.last_r * csz + 2, csz - 4, csz - 4};
        ui_fill_rect_fast(lc, 0xe8, fb);
    }

    /* Grid lines */
    for (int i = 0; i <= CARO_N; ++i) {
        uint8_t ink = (i == 0 || i == CARO_N) ? UI_GRAY_BLACK : 0x80;
        ui_fill_rect_fast((EpdRect){bx + i * csz, by, (i == 0 || i == CARO_N) ? 2 : 1, bsz + 1}, ink, fb);
        ui_fill_rect_fast((EpdRect){bx, by + i * csz, bsz + 1, (i == 0 || i == CARO_N) ? 2 : 1}, ink, fb);
    }
    /* Star points (center & corners) */
    const int stars[5][2] = {{3, 3}, {3, 9}, {6, 6}, {9, 3}, {9, 9}};
    for (int i = 0; i < 5; ++i) {
        epd_fill_circle(bx + stars[i][1] * csz + csz / 2, by + stars[i][0] * csz + csz / 2, 3, 0x60, fb);
    }
    /* Stones */
    for (int r = 0; r < CARO_N; ++r) {
        for (int c = 0; c < CARO_N; ++c) {
            uint8_t v = s_caro.cells[r * CARO_N + c];
            if (!v) continue;
            int cx = bx + c * csz + csz / 2;
            int cy = by + r * csz + csz / 2;
            if (v == 1) draw_caro_x(fb, cx, cy, 13, UI_GRAY_BLACK);
            else draw_caro_o(fb, cx, cy, 14, 0x20);
        }
    }

    ui_text_box(fb, (EpdRect){36, 864, 612, 36}, 19,
                "Bạn đi X (đậm) · Máy AI đi O (tròn) · Xếp đủ 5 quân thẳng hàng để thắng",
                EPD_DRAW_ALIGN_CENTER, false);

    EpdRect undo_b = {36, 1114, 296, 68}, hub_b = {352, 1114, 296, 68};
    ui_fill_round_rect(fb, undo_b, 20, s_caro.move_count ? 0xe0 : 0xf4);
    ui_draw_control_frame(fb, undo_b, 20, s_caro.move_count ? 0x30 : 0xa0);
    ui_text_box(fb, undo_b, 23, "Đi lại", EPD_DRAW_ALIGN_CENTER, false);
    ui_fill_round_rect(fb, hub_b, 20, UI_GRAY_BLACK);
    ui_text_box(fb, hub_b, 23, "Kho Game", EPD_DRAW_ALIGN_CENTER, true);
}

static void on_enter(app_ctx_t *ctx) {
    (void)ctx;
    load_best_score();
    if (!s_2048_ready) { game2048_init(&s_2048, s_best_2048, seed_now()); s_2048_ready = true; }
    if (!s_sudoku_ready) { sudoku_generate(&s_sudoku, 0, seed_now()); s_sudoku_ready = true; }
    if (!s_caro_ready) { caro_init(&s_caro); s_caro_ready = true; }
}

static void render(app_ctx_t *ctx, uint8_t *fb) {
    (void)ctx;
    ui_clear_page(fb);
    ui_fill_rect_fast((EpdRect){0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT}, UI_GRAY_WHITE, fb);
    if (s_view == GAME_VIEW_HUB) render_hub(fb);
    else if (s_view == GAME_VIEW_2048) render_2048(fb);
    else if (s_view == GAME_VIEW_SUDOKU) render_sudoku(fb);
    else render_caro(fb);
}

static app_redraw_t on_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    extern const app_desc_t app_dashboard;
    if (s_view == GAME_VIEW_2048) {
        int dir = -1;
        if (ev->type == UI_GESTURE_SWIPE_L) dir = 0;
        else if (ev->type == UI_GESTURE_SWIPE_R) dir = 1;
        else if (ev->type == UI_GESTURE_SWIPE_U) dir = 2;
        else if (ev->type == UI_GESTURE_SWIPE_D) dir = 3;
        if (dir >= 0) {
            if (game2048_move(&s_2048, dir)) {
                save_best_score(s_2048.best);
                return APP_REDRAW_PAGE;
            }
            return APP_REDRAW_NONE;
        }
    }
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    int x = ev->x0, y = ev->y0;

    if (ui_rect_hit((EpdRect){36, 78, 60, 60}, x, y)) {
        if (s_view == GAME_VIEW_HUB) { ctx->request_app = &app_dashboard; return APP_REDRAW_NONE; }
        s_view = GAME_VIEW_HUB;
        return APP_REDRAW_PAGE;
    }

    if (s_view == GAME_VIEW_HUB) {
        for (int i = 0; i < 3; ++i) {
            if (ui_rect_hit((EpdRect){36, 224 + i * 246, 612, 222}, x, y)) {
                s_view = (game_view_t)(GAME_VIEW_2048 + i);
                return APP_REDRAW_PAGE;
            }
        }
        if (ui_rect_hit((EpdRect){36, 1114, 612, 68}, x, y)) {
            ctx->request_app = &app_dashboard;
            return APP_REDRAW_NONE;
        }
        return APP_REDRAW_NONE;
    }

    if (s_view == GAME_VIEW_2048) {
        if (ui_rect_hit((EpdRect){496, 88, 152, 48}, x, y)) {
            game2048_init(&s_2048, s_best_2048, seed_now());
            return APP_REDRAW_PAGE;
        }
        const int map_dir[4] = {0, 2, 3, 1}; /* Trái, Lên, Xuống, Phải */
        for (int i = 0; i < 4; ++i) {
            if (ui_rect_hit((EpdRect){36 + i * 156, 948, 144, 68}, x, y)) {
                if (game2048_move(&s_2048, map_dir[i])) {
                    save_best_score(s_2048.best);
                    return APP_REDRAW_PAGE;
                }
                return APP_REDRAW_NONE;
            }
        }
        if (ui_rect_hit((EpdRect){36, 1114, 296, 68}, x, y)) {
            return game2048_undo(&s_2048) ? APP_REDRAW_PAGE : APP_REDRAW_NONE;
        }
        if (ui_rect_hit((EpdRect){352, 1114, 296, 68}, x, y)) {
            s_view = GAME_VIEW_HUB;
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }

    if (s_view == GAME_VIEW_SUDOKU) {
        if (ui_rect_hit((EpdRect){496, 88, 152, 48}, x, y)) {
            sudoku_generate(&s_sudoku, s_sudoku.difficulty, seed_now());
            return APP_REDRAW_PAGE;
        }
        for (int i = 0; i < 3; ++i) {
            if (ui_rect_hit((EpdRect){36 + i * 144, 168, 132, 46}, x, y)) {
                sudoku_generate(&s_sudoku, (uint8_t)i, seed_now());
                return APP_REDRAW_PAGE;
            }
        }
        if (ui_rect_hit((EpdRect){496, 168, 152, 46}, x, y)) {
            return sudoku_hint(&s_sudoku) ? APP_REDRAW_PAGE : APP_REDRAW_NONE;
        }
        if (x >= 45 && x < 45 + 66 * 9 && y >= 232 && y < 232 + 66 * 9) {
            s_sudoku.sel_c = (int8_t)((x - 45) / 66);
            s_sudoku.sel_r = (int8_t)((y - 232) / 66);
            return APP_REDRAW_PAGE;
        }
        for (int i = 0; i < 10; ++i) {
            int row = i / 5, col = i % 5;
            if (ui_rect_hit((EpdRect){36 + col * 124, 892 + row * 82, 116, 70}, x, y)) {
                uint8_t val = (i == 9) ? 0 : (uint8_t)(i + 1);
                return sudoku_set_cell(&s_sudoku, s_sudoku.sel_r, s_sudoku.sel_c, val)
                    ? APP_REDRAW_PAGE : APP_REDRAW_NONE;
            }
        }
        if (ui_rect_hit((EpdRect){36, 1114, 612, 68}, x, y)) {
            s_view = GAME_VIEW_HUB;
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }

    /* GAME_VIEW_CARO */
    if (ui_rect_hit((EpdRect){496, 88, 152, 48}, x, y)) {
        caro_init(&s_caro);
        return APP_REDRAW_PAGE;
    }
    if (x >= 43 && x < 43 + 46 * CARO_N && y >= 244 && y < 244 + 46 * CARO_N) {
        int c = (x - 43) / 46;
        int r = (y - 244) / 46;
        if (caro_place(&s_caro, r, c, 1)) {
            if (!s_caro.winner) (void)caro_ai_move(&s_caro);
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if (ui_rect_hit((EpdRect){36, 1114, 296, 68}, x, y)) {
        return caro_undo(&s_caro) ? APP_REDRAW_PAGE : APP_REDRAW_NONE;
    }
    if (ui_rect_hit((EpdRect){352, 1114, 296, 68}, x, y)) {
        s_view = GAME_VIEW_HUB;
        return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}

static app_redraw_t on_key(app_ctx_t *ctx, int key) {
    extern const app_desc_t app_dashboard;
    if (key == UI_KEY_2) {
        if (s_view != GAME_VIEW_HUB) { s_view = GAME_VIEW_HUB; return APP_REDRAW_PAGE; }
        ctx->request_app = &app_dashboard;
        return APP_REDRAW_NONE;
    }
    if (s_view == GAME_VIEW_2048) {
        if (key == UI_KEY_1 && game2048_move(&s_2048, 0)) { save_best_score(s_2048.best); return APP_REDRAW_PAGE; }
        if (key == UI_KEY_3 && game2048_move(&s_2048, 1)) { save_best_score(s_2048.best); return APP_REDRAW_PAGE; }
    }
    return APP_REDRAW_NONE;
}

static bool no_menu_handle(app_ctx_t *ctx) { (void)ctx; return false; }

const app_desc_t app_games = {
    .title = "Kho Game",
    .detail = "2048 · Sudoku · Cờ Caro AI",
    .enter_full = true,
    .owns_keys = true,
    .menu_handle_enabled = no_menu_handle,
    .on_enter = on_enter,
    .render = render,
    .on_gesture = on_gesture,
    .on_key = on_key,
};

#endif
