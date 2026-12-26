/*
 * SPDX-FileCopyrightText: 2026 MasterStupid
 * SPDX-License-Identifier: Apache-2.0
 *
 * Offline Vietnamese Lunar Calendar (Hoàng Lịch Việt Nam, UTC+7).
 * Daily tear-off bloc view + full monthly solar/lunar grid.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "app.h"
#include "app_registry.h"
#include "epdiy.h"
#include "read_pico_pmu.h"
#include "ui_gesture.h"
#include "ui_kit.h"
#include "ui_menu.h"
#include "ui_nav.h"
#include "vi_lunar.h"

#if KIIKO_BOARD_METALIO47

typedef enum {
    LUNAR_VIEW_BLOC = 0,
    LUNAR_VIEW_MONTH = 1,
} lunar_view_t;

static lunar_view_t s_view = LUNAR_VIEW_BLOC;
static int s_day = 26, s_month = 12, s_year = 2026;
static int s_today_d = 26, s_today_m = 12, s_today_y = 2026;
static bool s_clock_valid = false;

static bool read_today(int *d, int *m, int *y) {
    time_t now = time(NULL);
    if (now < 1704067200) {
        const pmu_snapshot_t *pmu = read_pico_pmu_get();
        if (pmu && pmu->time_synced && pmu->unix_sec >= 1704067200) now = pmu->unix_sec;
    }
    if (now < 1704067200) return false;
    time_t vn = now + 7 * 3600;
    struct tm tm_vn = {0};
    gmtime_r(&vn, &tm_vn);
    *d = tm_vn.tm_mday;
    *m = tm_vn.tm_mon + 1;
    *y = tm_vn.tm_year + 1900;
    return true;
}

static void step_day(int delta) {
    int md = vi_lunar_days_in_solar_month(s_month, s_year);
    s_day += delta;
    while (s_day > md) {
        s_day -= md;
        if (++s_month > 12) { s_month = 1; if (s_year < 2099) ++s_year; }
        md = vi_lunar_days_in_solar_month(s_month, s_year);
    }
    while (s_day < 1) {
        if (--s_month < 1) { s_month = 12; if (s_year > 1901) --s_year; }
        md = vi_lunar_days_in_solar_month(s_month, s_year);
        s_day += md;
    }
}

static void step_month(int delta) {
    s_month += delta;
    while (s_month > 12) { s_month -= 12; if (s_year < 2099) ++s_year; }
    while (s_month < 1)  { s_month += 12; if (s_year > 1901) --s_year; }
    int md = vi_lunar_days_in_solar_month(s_month, s_year);
    if (s_day > md) s_day = md;
}

static void draw_header(uint8_t *fb) {
    ui_nav_status(fb);
    ui_nav_back(fb, 36, 78);
    ui_text(fb, 114, 91, 38, "Lịch Âm", EPD_DRAW_ALIGN_LEFT, false);

    EpdRect mode_btn = {416, 88, 132, 48};
    ui_fill_round_rect(fb, mode_btn, 22, 0xe8);
    ui_draw_control_frame(fb, mode_btn, 22, 0x50);
    ui_text_box(fb, mode_btn, 19, s_view == LUNAR_VIEW_BLOC ? "Lịch tháng" : "Tờ lịch",
                EPD_DRAW_ALIGN_CENTER, false);

    EpdRect today_btn = {556, 88, 92, 48};
    ui_fill_round_rect(fb, today_btn, 22, UI_GRAY_BLACK);
    ui_text_box(fb, today_btn, 19, "Hôm nay", EPD_DRAW_ALIGN_CENTER, true);
}

static void draw_bottom_bar(uint8_t *fb) {
    ui_hairline(fb, 1096, 36, 612, 0xb0);
    const char *lbl[4] = {
        s_view == LUNAR_VIEW_BLOC ? "Hôm qua" : "Tháng trước",
        s_view == LUNAR_VIEW_BLOC ? "Xem tháng" : "Tờ lịch",
        s_view == LUNAR_VIEW_BLOC ? "Ngày mai" : "Tháng sau",
        "Trang chủ"
    };
    for (int i = 0; i < 4; ++i) {
        EpdRect b = {36 + i * 156, 1114, 144, 68};
        bool primary = (i == 3);
        ui_fill_round_rect(fb, b, 20, primary ? UI_GRAY_BLACK : 0xee);
        ui_draw_control_frame(fb, b, 20, primary ? UI_GRAY_BLACK : 0x60);
        ui_text_box(fb, (EpdRect){b.x + 6, b.y + 8, b.width - 12, b.height - 16},
                    19, lbl[i], EPD_DRAW_ALIGN_CENTER, primary);
    }
}

static void draw_bloc_view(uint8_t *fb) {
    vi_lunar_date_t ld = vi_lunar_from_solar(s_day, s_month, s_year);
    char buf[128];

    /* Top dark calendar banner */
    EpdRect topbar = {36, 170, 612, 68};
    ui_fill_round_rect(fb, topbar, 22, UI_GRAY_BLACK);
    ui_fill_rect_fast((EpdRect){36, 210, 612, 28}, UI_GRAY_BLACK, fb);
    ui_draw_icon(fb, 76, 204, 28, UI_ICON_CHEVRON_LEFT, UI_GRAY_WHITE);
    ui_draw_icon(fb, 608, 204, 28, UI_ICON_CHEVRON_RIGHT, UI_GRAY_WHITE);
    snprintf(buf, sizeof(buf), "THÁNG %d  ·  NĂM %d", s_month, s_year);
    ui_text_box(fb, (EpdRect){120, 180, 444, 48}, 28, buf, EPD_DRAW_ALIGN_CENTER, true);

    /* Main tear-off bloc card */
    EpdRect card = {36, 238, 612, 434};
    ui_fill_round_rect(fb, card, 22, UI_GRAY_WHITE);
    ui_fill_rect_fast((EpdRect){36, 238, 612, 22}, UI_GRAY_WHITE, fb);
    ui_draw_control_frame(fb, card, 22, UI_GRAY_BLACK);
    ui_draw_round_rect(fb, (EpdRect){44, 246, 596, 418}, 18, 0x90);

    /* Huge solar day number */
    snprintf(buf, sizeof(buf), "%02d", s_day);
    ui_text_vc(fb, 342, 366, 140, buf, EPD_DRAW_ALIGN_CENTER, false);

    /* Weekday + holiday badge */
    ui_text_box(fb, (EpdRect){80, 466, 524, 46}, 34, vi_lunar_weekday_name(ld.weekday),
                EPD_DRAW_ALIGN_CENTER, false);
    const char *hol = vi_lunar_holiday(&ld);
    if (hol) {
        EpdRect tag = {152, 520, 380, 44};
        ui_fill_round_rect(fb, tag, 22, UI_GRAY_BLACK);
        ui_text_box(fb, (EpdRect){tag.x + 12, tag.y + 4, tag.width - 24, tag.height - 8},
                    21, hol, EPD_DRAW_ALIGN_CENTER, true);
    } else if (!s_clock_valid) {
        ui_text_box(fb, (EpdRect){80, 524, 524, 34}, 19,
                    "Mẹo: đồng bộ giờ Wi-Fi trong Cài đặt để tự định vị Hôm nay",
                    EPD_DRAW_ALIGN_CENTER, false);
    }

    ui_hairline(fb, 582, 72, 540, 0x80);
    snprintf(buf, sizeof(buf), "Âm lịch: Ngày %d tháng %d%s · Năm %s %s",
             ld.lunar_day, ld.lunar_month, ld.is_leap ? " (nhuận)" : "",
             vi_lunar_can_name(ld.year_can), vi_lunar_chi_name(ld.year_chi));
    ui_text_box(fb, (EpdRect){54, 596, 576, 56}, 25, buf, EPD_DRAW_ALIGN_CENTER, false);

    /* 3 Can-Chi & Tiết khí cards */
    const char *c_lbl[3] = {"Ngày Can Chi", "Tháng Can Chi", "Tiết khí"};
    char c_val[3][48];
    snprintf(c_val[0], sizeof(c_val[0]), "%s %s",
             vi_lunar_can_name(ld.day_can), vi_lunar_chi_name(ld.day_chi));
    snprintf(c_val[1], sizeof(c_val[1]), "%s %s",
             vi_lunar_can_name(ld.month_can), vi_lunar_chi_name(ld.month_chi));
    snprintf(c_val[2], sizeof(c_val[2]), "%s", vi_lunar_tiet_khi_name(ld.tiet_khi));
    for (int i = 0; i < 3; ++i) {
        EpdRect c = {36 + i * 208, 692, 196, 118};
        ui_fill_round_rect(fb, c, 20, 0xf4);
        ui_draw_control_frame(fb, c, 20, 0x70);
        ui_text_box(fb, (EpdRect){c.x + 10, c.y + 16, c.width - 20, 32}, 18, c_lbl[i], EPD_DRAW_ALIGN_CENTER, false);
        ui_text_box(fb, (EpdRect){c.x + 10, c.y + 56, c.width - 20, 44}, 25, c_val[i], EPD_DRAW_ALIGN_CENTER, false);
    }

    /* Giờ Hoàng Đạo 2x3 grid card */
    EpdRect hd_card = {36, 830, 612, 238};
    ui_fill_round_rect(fb, hd_card, 22, UI_GRAY_WHITE);
    ui_draw_control_frame(fb, hd_card, 22, 0x50);
    ui_text_box(fb, (EpdRect){58, 846, 568, 36}, 23, "Giờ Hoàng Đạo trong ngày", EPD_DRAW_ALIGN_LEFT, false);
    ui_hairline(fb, 892, 58, 568, 0xc0);
    static const char *const k_hr[12] = {
        "Tý (23-01h)", "Sửu (01-03h)", "Dần (03-05h)", "Mão (05-07h)",
        "Thìn (07-09h)", "Tỵ (09-11h)", "Ngọ (11-13h)", "Mùi (13-15h)",
        "Thân (15-17h)", "Dậu (17-19h)", "Tuất (19-21h)", "Hợi (21-23h)"
    };
    int slot = 0;
    for (int i = 0; i < 12 && slot < 6; ++i) {
        if (!(ld.hoang_dao & (1u << i))) continue;
        int col = slot % 3, row = slot / 3;
        EpdRect pill = {54 + col * 194, 912 + row * 72, 182, 56};
        ui_fill_round_rect(fb, pill, 16, 0xee);
        ui_draw_control_frame(fb, pill, 16, 0x80);
        ui_text_box(fb, (EpdRect){pill.x + 6, pill.y + 8, pill.width - 12, pill.height - 16},
                    19, k_hr[i], EPD_DRAW_ALIGN_CENTER, false);
        ++slot;
    }
}

static void draw_month_view(uint8_t *fb) {
    char buf[160];
    /* Month header bar */
    EpdRect topbar = {36, 170, 612, 64};
    ui_fill_round_rect(fb, topbar, 20, UI_GRAY_BLACK);
    ui_draw_icon(fb, 76, 202, 28, UI_ICON_CHEVRON_LEFT, UI_GRAY_WHITE);
    ui_draw_icon(fb, 608, 202, 28, UI_ICON_CHEVRON_RIGHT, UI_GRAY_WHITE);
    snprintf(buf, sizeof(buf), "Tháng %d / %d", s_month, s_year);
    ui_text_box(fb, (EpdRect){120, 178, 444, 48}, 28, buf, EPD_DRAW_ALIGN_CENTER, true);

    /* Weekday headers */
    for (int c = 0; c < 7; ++c) {
        EpdRect h = {36 + c * 88, 248, 84, 38};
        ui_text_box(fb, h, 20, vi_lunar_weekday_short(c), EPD_DRAW_ALIGN_CENTER, false);
    }
    ui_hairline(fb, 290, 36, 612, 0x80);

    vi_lunar_date_t first = vi_lunar_from_solar(1, s_month, s_year);
    int start_wd = first.weekday; /* 0 = CN .. 6 = T7 */
    int md = vi_lunar_days_in_solar_month(s_month, s_year);

    for (int d = 1; d <= md; ++d) {
        int idx = start_wd + d - 1;
        int row = idx / 7, col = idx % 7;
        EpdRect cell = {36 + col * 88, 300 + row * 92, 84, 86};
        bool selected = (d == s_day);
        bool is_today = (s_clock_valid && d == s_today_d && s_month == s_today_m && s_year == s_today_y);
        vi_lunar_date_t ld = vi_lunar_from_solar(d, s_month, s_year);
        const char *hol = vi_lunar_holiday(&ld);

        if (selected) {
            ui_fill_round_rect(fb, cell, 16, UI_GRAY_BLACK);
        } else {
            ui_fill_round_rect(fb, cell, 16, (ld.lunar_day == 1 || ld.lunar_day == 15) ? 0xe8 : 0xf8);
            ui_draw_control_frame(fb, cell, 16, is_today ? UI_GRAY_BLACK : 0xb0);
            if (is_today) {
                ui_draw_round_rect(fb, (EpdRect){cell.x + 2, cell.y + 2, cell.width - 4, cell.height - 4},
                                   14, UI_GRAY_BLACK);
            }
        }
        char sday[16], lday[28];
        snprintf(sday, sizeof(sday), "%d", d);
        if (ld.lunar_day == 1) snprintf(lday, sizeof(lday), "%d/%d", ld.lunar_day, ld.lunar_month);
        else snprintf(lday, sizeof(lday), "%d", ld.lunar_day);
        ui_text_box(fb, (EpdRect){cell.x + 4, cell.y + 10, cell.width - 8, 36},
                    26, sday, EPD_DRAW_ALIGN_CENTER, selected);
        ui_text_box(fb, (EpdRect){cell.x + 4, cell.y + 48, cell.width - 8, 28},
                    16, lday, EPD_DRAW_ALIGN_CENTER, selected);
        if (hol || ld.lunar_day == 1 || ld.lunar_day == 15) {
            epd_fill_circle(cell.x + cell.width - 12, cell.y + 12, 3,
                            selected ? UI_GRAY_WHITE : UI_GRAY_BLACK, fb);
        }
    }

    /* Selected day summary card */
    vi_lunar_date_t sel = vi_lunar_from_solar(s_day, s_month, s_year);
    EpdRect sum = {36, 864, 612, 206};
    ui_fill_round_rect(fb, sum, 22, 0xf6);
    ui_draw_control_frame(fb, sum, 22, 0x50);
    snprintf(buf, sizeof(buf), "%s · %02d/%02d/%04d",
             vi_lunar_weekday_name(sel.weekday), s_day, s_month, s_year);
    ui_text_box(fb, (EpdRect){58, 880, 568, 38}, 26, buf, EPD_DRAW_ALIGN_LEFT, false);
    snprintf(buf, sizeof(buf), "Âm lịch: %d/%d%s/%d · %s %s · %s",
             sel.lunar_day, sel.lunar_month, sel.is_leap ? " (N)" : "", sel.lunar_year,
             vi_lunar_can_name(sel.year_can), vi_lunar_chi_name(sel.year_chi),
             vi_lunar_tiet_khi_name(sel.tiet_khi));
    ui_text_box(fb, (EpdRect){58, 926, 568, 36}, 21, buf, EPD_DRAW_ALIGN_LEFT, false);
    const char *hol = vi_lunar_holiday(&sel);
    if (hol) {
        snprintf(buf, sizeof(buf), "Ngày lễ: %s", hol);
        ui_text_box(fb, (EpdRect){58, 968, 568, 34}, 20, buf, EPD_DRAW_ALIGN_LEFT, false);
    } else {
        char hd[128];
        vi_lunar_format_hoang_dao(sel.hoang_dao, hd, sizeof(hd));
        ui_text_box(fb, (EpdRect){58, 968, 568, 34}, 17, hd, EPD_DRAW_ALIGN_LEFT, false);
    }
    ui_text_box(fb, (EpdRect){58, 1014, 568, 36}, 18,
                "Chạm lại ngày đang chọn để mở Tờ lịch chi tiết", EPD_DRAW_ALIGN_LEFT, false);
}

static void on_enter(app_ctx_t *ctx) {
    (void)ctx;
    s_clock_valid = read_today(&s_today_d, &s_today_m, &s_today_y);
    if (s_clock_valid) {
        s_day = s_today_d;
        s_month = s_today_m;
        s_year = s_today_y;
    }
}

static void render(app_ctx_t *ctx, uint8_t *fb) {
    (void)ctx;
    ui_clear_page(fb);
    ui_fill_rect_fast((EpdRect){0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT}, UI_GRAY_WHITE, fb);
    draw_header(fb);
    if (s_view == LUNAR_VIEW_BLOC) draw_bloc_view(fb);
    else draw_month_view(fb);
    draw_bottom_bar(fb);
}

static app_redraw_t on_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (ev->type == UI_GESTURE_SWIPE_L) {
        if (s_view == LUNAR_VIEW_BLOC) step_day(1); else step_month(1);
        return APP_REDRAW_PAGE;
    }
    if (ev->type == UI_GESTURE_SWIPE_R) {
        if (s_view == LUNAR_VIEW_BLOC) step_day(-1); else step_month(-1);
        return APP_REDRAW_PAGE;
    }
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    int x = ev->x0, y = ev->y0;
    extern const app_desc_t app_dashboard;
    if (ui_rect_hit((EpdRect){36, 78, 60, 60}, x, y)) {
        ctx->request_app = &app_dashboard;
        return APP_REDRAW_NONE;
    }
    if (ui_rect_hit((EpdRect){416, 88, 132, 48}, x, y)) {
        s_view = s_view == LUNAR_VIEW_BLOC ? LUNAR_VIEW_MONTH : LUNAR_VIEW_BLOC;
        return APP_REDRAW_PAGE;
    }
    if (ui_rect_hit((EpdRect){556, 88, 92, 48}, x, y)) {
        s_clock_valid = read_today(&s_today_d, &s_today_m, &s_today_y);
        s_day = s_today_d; s_month = s_today_m; s_year = s_today_y;
        return APP_REDRAW_PAGE;
    }
    /* Top calendar prev / next chevrons */
    if (ui_rect_hit((EpdRect){36, 170, 92, 68}, x, y)) {
        if (s_view == LUNAR_VIEW_BLOC) step_day(-1); else step_month(-1);
        return APP_REDRAW_PAGE;
    }
    if (ui_rect_hit((EpdRect){556, 170, 92, 68}, x, y)) {
        if (s_view == LUNAR_VIEW_BLOC) step_day(1); else step_month(1);
        return APP_REDRAW_PAGE;
    }
    /* Month grid cell tap */
    if (s_view == LUNAR_VIEW_MONTH && y >= 300 && y < 852 && x >= 36 && x < 648) {
        int col = (x - 36) / 88;
        int row = (y - 300) / 92;
        if (col >= 0 && col < 7 && row >= 0 && row < 6) {
            vi_lunar_date_t first = vi_lunar_from_solar(1, s_month, s_year);
            int d = row * 7 + col - first.weekday + 1;
            int md = vi_lunar_days_in_solar_month(s_month, s_year);
            if (d >= 1 && d <= md) {
                if (d == s_day) s_view = LUNAR_VIEW_BLOC;
                else s_day = d;
                return APP_REDRAW_PAGE;
            }
        }
    }
    /* Bottom 4-button bar */
    for (int i = 0; i < 4; ++i) {
        if (!ui_rect_hit((EpdRect){36 + i * 156, 1114, 144, 68}, x, y)) continue;
        if (i == 0) { if (s_view == LUNAR_VIEW_BLOC) step_day(-1); else step_month(-1); return APP_REDRAW_PAGE; }
        if (i == 1) { s_view = s_view == LUNAR_VIEW_BLOC ? LUNAR_VIEW_MONTH : LUNAR_VIEW_BLOC; return APP_REDRAW_PAGE; }
        if (i == 2) { if (s_view == LUNAR_VIEW_BLOC) step_day(1); else step_month(1); return APP_REDRAW_PAGE; }
        ctx->request_app = &app_dashboard;
        return APP_REDRAW_NONE;
    }
    return APP_REDRAW_NONE;
}

static app_redraw_t on_key(app_ctx_t *ctx, int key) {
    extern const app_desc_t app_dashboard;
    if (key == UI_KEY_1) { if (s_view == LUNAR_VIEW_BLOC) step_day(-1); else step_month(-1); return APP_REDRAW_PAGE; }
    if (key == UI_KEY_3) { if (s_view == LUNAR_VIEW_BLOC) step_day(1); else step_month(1); return APP_REDRAW_PAGE; }
    if (key == UI_KEY_2) { ctx->request_app = &app_dashboard; return APP_REDRAW_NONE; }
    return APP_REDRAW_NONE;
}

static bool no_menu_handle(app_ctx_t *ctx) { (void)ctx; return false; }

const app_desc_t app_lunar = {
    .title = "Lịch Âm",
    .detail = "Hoàng Lịch Việt Nam (UTC+7)",
    .enter_full = true,
    .owns_keys = true,
    .menu_handle_enabled = no_menu_handle,
    .on_enter = on_enter,
    .render = render,
    .on_gesture = on_gesture,
    .on_key = on_key,
};

#endif
