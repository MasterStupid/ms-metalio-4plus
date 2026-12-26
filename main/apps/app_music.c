/*
 * SPDX-FileCopyrightText: 2026 MasterStupid
 * SPDX-License-Identifier: Apache-2.0
 *
 * Mstupid Music & Bluetooth Audio Player for Metalio E-Ink 4 Plus (ESP32-S31).
 * Supports MP3/WAV playback via onboard BH1098G + NS4150B speaker, Bluetooth
 * headphone TX pairing, Bluetooth speaker RX mode, background playback while
 * reading, sleep timer, hardware volume keys, and Pocket Lock mode.
 */
#if KIIKO_BOARD_METALIO47
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "app.h"
#include "app_content_open.h"
#include "app_registry.h"
#include "display.h"
#include "esp_heap_caps.h"
#include "metalio_audio.h"
#include "read_pico_sd.h"
#include "ui_gesture.h"
#include "ui_kit.h"
#include "ui_menu.h"
#include "ui_nav.h"

#define MUSIC_LIST_MAX   128
#define MUSIC_ROWS       8

typedef enum {
    MUSIC_VIEW_PLAYER = 0,
    MUSIC_VIEW_LIST   = 1,
    MUSIC_VIEW_BT     = 2,
    MUSIC_VIEW_POCKET = 3,
} music_view_t;

typedef struct {
    char name[96];
    char path[METALIO_AUDIO_PATH_MAX];
} music_item_t;

static music_view_t s_view;
static music_item_t *s_items;
static int s_item_count;
static int s_list_page;
static char s_req_path[METALIO_AUDIO_PATH_MAX];
static int64_t s_last_tick_ms;
static int64_t s_last_unlock_tap_ms;
static uint32_t s_last_drawn_sec;
static bool s_last_bt_scanning;
static metalio_audio_state_t s_last_state;

bool app_music_request_open(const char *path) {
    if (!path || !path[0] || !metalio_audio_is_supported_ext(path)) return false;
    if (strnlen(path, sizeof(s_req_path)) >= sizeof(s_req_path)) return false;
    snprintf(s_req_path, sizeof(s_req_path), "%s", path);
    return true;
}

static bool ensure_items(void) {
    if (!s_items) {
        s_items = (music_item_t *)heap_caps_calloc(
            MUSIC_LIST_MAX, sizeof(music_item_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    return s_items != NULL;
}

static int cmp_item(const void *a, const void *b) {
    return strcasecmp(((const music_item_t *)a)->name, ((const music_item_t *)b)->name);
}

static void scan_folder(const char *dir) {
    if (!ensure_items()) return;
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while (s_item_count < MUSIC_LIST_MAX && (e = readdir(d)) != NULL) {
        if (!e->d_name[0] || e->d_name[0] == '.') continue;
        if (!metalio_audio_is_supported_ext(e->d_name)) continue;
        char full[METALIO_AUDIO_PATH_MAX];
        if (snprintf(full, sizeof(full), "%s/%s", dir, e->d_name) >= (int)sizeof(full)) continue;
        struct stat st;
        if (stat(full, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        bool dup = false;
        for (int i = 0; i < s_item_count; ++i) {
            if (!strcmp(s_items[i].path, full)) { dup = true; break; }
        }
        if (dup) continue;
        snprintf(s_items[s_item_count].path, sizeof(s_items[0].path), "%s", full);
        snprintf(s_items[s_item_count].name, sizeof(s_items[0].name), "%.95s", e->d_name);
        ++s_item_count;
    }
    closedir(d);
}

static void scan_library(void) {
    s_item_count = 0;
    read_pico_sd_info_t sd = {0};
    read_pico_sd_get_info(&sd);
    if (!sd.mounted) return;
    scan_folder("/sdcard/music");
    scan_folder("/sdcard/audio");
    scan_folder("/sdcard");
    if (s_item_count > 1) qsort(s_items, (size_t)s_item_count, sizeof(music_item_t), cmp_item);
    if (s_list_page * MUSIC_ROWS >= s_item_count) s_list_page = 0;
}

static void fmt_mmss(char *out, size_t cap, uint32_t ms) {
    uint32_t sec = ms / 1000u;
    snprintf(out, cap, "%02u:%02u", (unsigned)(sec / 60u), (unsigned)(sec % 60u));
}

static void fit_label(char *buf, size_t cap, int px, int max_w) {
    if (!buf || !buf[0] || cap < 5) return;
    if (ui_text_fixed_width_px(px, buf) <= max_w) return;
    size_t len = strlen(buf);
    if (len + 4 > cap) len = cap - 4;
    while (len > 1) {
        --len;
        while (len > 0 && (((unsigned char)buf[len] & 0xC0u) == 0x80u)) --len;
        buf[len] = '\0';
        char tmp[144];
        int n = snprintf(tmp, sizeof(tmp), "%s...", buf);
        if (n > 0 && ui_text_fixed_width_px(px, tmp) <= max_w) {
            if (len + 4 <= cap) {
                memcpy(buf + len, "...", 4);
            }
            return;
        }
    }
}

/* Vector transport icons (100% glyph-independent, razor sharp on E-Ink). */
static void draw_play_icon(uint8_t *fb, int cx, int cy, int r, uint8_t color) {
    for (int dx = -r / 2; dx <= r / 2; ++dx) {
        int span = (r - (dx + r / 2)) * 7 / 10;
        if (span < 0) span = 0;
        epd_draw_vline(cx + dx + 2, cy - span, span * 2 + 1, color, fb);
    }
}

static void draw_pause_icon(uint8_t *fb, int cx, int cy, int h, uint8_t color) {
    int w = 6, gap = 7;
    ui_fill_rect_fast((EpdRect){cx - gap / 2 - w, cy - h / 2, w, h}, color, fb);
    ui_fill_rect_fast((EpdRect){cx + gap / 2, cy - h / 2, w, h}, color, fb);
}

static void draw_prev_icon(uint8_t *fb, int cx, int cy, uint8_t color) {
    ui_fill_rect_fast((EpdRect){cx - 12, cy - 11, 4, 22}, color, fb);
    for (int dx = 0; dx <= 12; ++dx) {
        int span = dx * 10 / 12;
        epd_draw_vline(cx - 6 + dx, cy - span, span * 2 + 1, color, fb);
    }
}

static void draw_next_icon(uint8_t *fb, int cx, int cy, uint8_t color) {
    for (int dx = 0; dx <= 12; ++dx) {
        int span = (12 - dx) * 10 / 12;
        epd_draw_vline(cx - 8 + dx, cy - span, span * 2 + 1, color, fb);
    }
    ui_fill_rect_fast((EpdRect){cx + 8, cy - 11, 4, 22}, color, fb);
}

static void draw_vinyl_art(uint8_t *fb, int cx, int cy, bool playing, const char *badge) {
    epd_fill_circle(cx, cy, 82, 0x20, fb);
    epd_draw_circle(cx, cy, 70, 0x60, fb);
    epd_draw_circle(cx, cy, 56, 0x50, fb);
    epd_draw_circle(cx, cy, 42, 0x60, fb);
    epd_fill_circle(cx, cy, 28, UI_GRAY_WHITE, fb);
    epd_draw_circle(cx, cy, 28, UI_GRAY_BLACK, fb);
    epd_fill_circle(cx, cy, 5, UI_GRAY_BLACK, fb);
    if (badge && badge[0]) {
        ui_text_vc(fb, cx, cy + 16, 14, badge, EPD_DRAW_ALIGN_CENTER, false);
    }
    /* Tonearm needle indicator */
    int tx = cx + 68, ty = cy - 64;
    epd_fill_circle(tx, ty, 7, UI_GRAY_BLACK, fb);
    int ex = playing ? cx + 44 : cx + 76;
    int ey = playing ? cy + 8 : cy + 16;
    epd_draw_line(tx, ty, ex, ey, UI_GRAY_BLACK, fb);
    epd_draw_line(tx + 1, ty, ex + 1, ey, UI_GRAY_BLACK, fb);
}

static void render_pocket(uint8_t *fb, const metalio_audio_status_t *st) {
    ui_clear_page(fb);
    ui_nav_status(fb);
    ui_text_vc(fb, 342, 210, 26, "Chế độ Nghe bỏ túi", EPD_DRAW_ALIGN_CENTER, false);
    draw_vinyl_art(fb, 342, 400, st->state == METALIO_AUDIO_PLAYING,
                   st->output == METALIO_AUDIO_OUT_BT_RX ? "BT RX" : (st->is_mp3 ? "MP3" : "WAV"));
    char title[96];
    snprintf(title, sizeof(title), "%s",
             st->title[0] ? st->title
                          : (st->output == METALIO_AUDIO_OUT_BT_RX ? "Đang nhận Bluetooth từ điện thoại" : "Chưa chọn bài hát"));
    fit_label(title, sizeof(title), 30, 580);
    ui_text_vc(fb, 342, 548, 30, title, EPD_DRAW_ALIGN_CENTER, false);
    char meta[80];
    char cur[16], tot[16];
    fmt_mmss(cur, sizeof(cur), st->position_ms);
    fmt_mmss(tot, sizeof(tot), st->duration_ms);
    snprintf(meta, sizeof(meta), "%s / %s · Âm lượng %u%%", cur, tot, (unsigned)st->volume);
    ui_text_vc(fb, 342, 600, 22, meta, EPD_DRAW_ALIGN_CENTER, false);
    ui_text_vc(fb, 342, 652, 20, "Cảm ứng đã khóa chống chạm nhầm trong túi", EPD_DRAW_ALIGN_CENTER, false);
    ui_text_vc(fb, 342, 686, 20, "Phím âm lượng bên hông vẫn điều chỉnh được", EPD_DRAW_ALIGN_CENTER, false);

    EpdRect unlock = {102, 1020, 480, 88};
    ui_fill_round_rect(fb, unlock, 44, UI_GRAY_BLACK);
    ui_text_vc(fb, 342, 1064, 24, "Chạm đúp vào đây để mở khóa", EPD_DRAW_ALIGN_CENTER, true);
}

static void render_list(uint8_t *fb, const metalio_audio_status_t *st) {
    ui_clear_page(fb);
    ui_nav_status(fb);
    ui_nav_back(fb, 36, 79);
    ui_text_vc(fb, 342, 107, 34, "Danh sách nhạc", EPD_DRAW_ALIGN_CENTER, false);
    EpdRect rescan = {536, 84, 112, 48};
    ui_draw_button(fb, rescan, "Quét lại", false);

    char sub[80];
    snprintf(sub, sizeof(sub), "%d bài hát · /music & thẻ nhớ TF", s_item_count);
    ui_text(fb, 36, 162, 20, sub, EPD_DRAW_ALIGN_LEFT, false);
    ui_hairline(fb, 198, 36, 612, UI_GRAY_LIGHT);

    if (s_item_count == 0) {
        ui_text_vc(fb, 342, 460, 26, "Chưa có tệp MP3 hoặc WAV", EPD_DRAW_ALIGN_CENTER, false);
        ui_text_vc(fb, 342, 510, 20, "Chép nhạc vào thư mục /music trên thẻ TF", EPD_DRAW_ALIGN_CENTER, false);
        ui_text_vc(fb, 342, 545, 20, "hoặc dùng Truyền sách Wi-Fi trên điện thoại.", EPD_DRAW_ALIGN_CENTER, false);
        return;
    }

    int pages = (s_item_count + MUSIC_ROWS - 1) / MUSIC_ROWS;
    for (int row = 0; row < MUSIC_ROWS; ++row) {
        int idx = s_list_page * MUSIC_ROWS + row;
        if (idx >= s_item_count) break;
        EpdRect box = {36, 214 + row * 104, 612, 88};
        bool current = st->path[0] && !strcmp(st->path, s_items[idx].path);
        ui_fill_round_rect(fb, box, 18, current ? 0xE0 : UI_GRAY_WHITE);
        ui_draw_round_rect(fb, box, 18, current ? UI_GRAY_BLACK : UI_GRAY_LIGHT);
        char label[112];
        snprintf(label, sizeof(label), "%s%s", current ? "• " : "", s_items[idx].name);
        fit_label(label, sizeof(label), 23, 520);
        ui_text_vc(fb, 58, box.y + 44, 23, label, EPD_DRAW_ALIGN_LEFT, false);
        ui_text_vc(fb, 624, box.y + 44, 24, "›", EPD_DRAW_ALIGN_RIGHT, false);
    }

    char pg[48];
    snprintf(pg, sizeof(pg), "Trang %d / %d", s_list_page + 1, pages);
    ui_draw_button(fb, (EpdRect){36, 1084, 152, 64}, "‹ Trước", false);
    ui_text_vc(fb, 342, 1116, 22, pg, EPD_DRAW_ALIGN_CENTER, false);
    ui_draw_button(fb, (EpdRect){496, 1084, 152, 64}, "Sau ›", false);
}

static void render_bt(uint8_t *fb, const metalio_audio_status_t *st) {
    ui_clear_page(fb);
    ui_nav_status(fb);
    ui_nav_back(fb, 36, 79);
    ui_text_vc(fb, 342, 107, 32, "Tai nghe Bluetooth", EPD_DRAW_ALIGN_CENTER, false);

    EpdRect card = {36, 164, 612, 166};
    ui_fill_round_rect(fb, card, 20, UI_GRAY_WHITE);
    ui_draw_round_rect(fb, card, 20, UI_GRAY_BLACK);
    ui_text(fb, 60, 190, 22, st->bt_connected ? "Đang kết nối:" : "Thiết bị đã lưu:", EPD_DRAW_ALIGN_LEFT, false);
    char cur[80];
    snprintf(cur, sizeof(cur), "%s",
             st->bt_connected_name[0] ? st->bt_connected_name : "Chưa ghép nối tai nghe");
    fit_label(cur, sizeof(cur), 26, 560);
    ui_text(fb, 60, 226, 26, cur, EPD_DRAW_ALIGN_LEFT, false);
    ui_draw_button(fb, (EpdRect){60, 266, 176, 48}, st->bt_scanning ? "Đang quét…" : "Quét BT", true);
    ui_draw_button(fb, (EpdRect){254, 266, 176, 48}, "Ngắt kết nối", false);
    ui_draw_button(fb, (EpdRect){448, 266, 176, 48}, "Quên ghép", false);

    ui_text(fb, 36, 360, 21, "Thiết bị quanh đây (chạm để ghép nối):", EPD_DRAW_ALIGN_LEFT, false);
    metalio_bt_device_t devs[8];
    size_t n = metalio_audio_bt_get_devices(devs, 8);
    if (n == 0) {
        ui_text_vc(fb, 342, 540, 22,
                   st->bt_scanning ? "Đang dò tìm tai nghe / loa Bluetooth..."
                                   : "Bật chế độ ghép nối trên tai nghe rồi bấm Quét BT",
                   EPD_DRAW_ALIGN_CENTER, false);
    } else {
        for (size_t i = 0; i < n; ++i) {
            EpdRect r = {36, 404 + (int)i * 86, 612, 74};
            ui_fill_round_rect(fb, r, 16, UI_GRAY_WHITE);
            ui_draw_round_rect(fb, r, 16, UI_GRAY_LIGHT);
            char nm[80];
            snprintf(nm, sizeof(nm), "%s", devs[i].name);
            fit_label(nm, sizeof(nm), 23, 440);
            ui_text_vc(fb, 58, r.y + 37, 23, nm, EPD_DRAW_ALIGN_LEFT, false);
            ui_text_vc(fb, 624, r.y + 37, 19, "Kết nối ›", EPD_DRAW_ALIGN_RIGHT, false);
        }
    }
    if (st->message[0]) {
        ui_text_vc(fb, 342, 1132, 20, st->message, EPD_DRAW_ALIGN_CENTER, false);
    }
}

static void render_player(uint8_t *fb, const metalio_audio_status_t *st) {
    ui_clear_page(fb);
    ui_nav_status(fb);
    ui_nav_back(fb, 36, 79);
    ui_text_vc(fb, 342, 107, 34, "Nghe nhạc", EPD_DRAW_ALIGN_CENTER, false);
    ui_draw_button(fb, (EpdRect){534, 84, 114, 48}, "Bỏ túi", false);

    /* Hero card with minimalist E-Ink vinyl artwork */
    EpdRect hero = {36, 152, 612, 336};
    ui_fill_round_rect(fb, hero, 24, UI_GRAY_WHITE);
    ui_draw_round_rect(fb, hero, 24, UI_GRAY_BLACK);
    const char *badge = st->output == METALIO_AUDIO_OUT_BT_RX ? "BT RX"
                        : (st->path[0] ? (st->is_mp3 ? "MP3" : "WAV") : "AUDIO");
    draw_vinyl_art(fb, 342, 260, st->state == METALIO_AUDIO_PLAYING, badge);

    char title[96];
    if (st->output == METALIO_AUDIO_OUT_BT_RX) {
        snprintf(title, sizeof(title), "Loa Bluetooth (nhận từ điện thoại)");
    } else if (st->title[0]) {
        snprintf(title, sizeof(title), "%s", st->title);
    } else {
        snprintf(title, sizeof(title), "Chọn bài hát để bắt đầu");
    }
    fit_label(title, sizeof(title), 28, 560);
    ui_text_vc(fb, 342, 384, 28, title, EPD_DRAW_ALIGN_CENTER, false);

    char sub[128];
    if (st->output == METALIO_AUDIO_OUT_BT_RX) {
        snprintf(sub, sizeof(sub), "Mở Bluetooth điện thoại và nối tới Metalio");
    } else if (st->artist[0]) {
        snprintf(sub, sizeof(sub), "%s · Bài %u/%u", st->artist,
                 (unsigned)(st->track_count ? st->track_index + 1u : 0u), (unsigned)st->track_count);
    } else if (st->track_count > 0) {
        snprintf(sub, sizeof(sub), "Bài %u / %u · %u Hz",
                 (unsigned)(st->track_index + 1u), (unsigned)st->track_count,
                 (unsigned)(st->sample_rate ? st->sample_rate : 16000u));
    } else {
        snprintf(sub, sizeof(sub), "%d bài có sẵn trong thẻ nhớ TF", s_item_count);
    }
    fit_label(sub, sizeof(sub), 20, 560);
    ui_text_vc(fb, 342, 428, 20, sub, EPD_DRAW_ALIGN_CENTER, false);

    /* Interactive progress bar */
    EpdRect bar = {54, 514, 576, 12};
    ui_fill_round_rect(fb, bar, 6, 0xD0);
    if (st->duration_ms > 0) {
        int fw = (int)((uint64_t)st->position_ms * (uint64_t)bar.width / st->duration_ms);
        if (fw > bar.width) fw = bar.width;
        if (fw > 4) ui_fill_round_rect(fb, (EpdRect){bar.x, bar.y, fw, bar.height}, 6, UI_GRAY_BLACK);
        epd_fill_circle(bar.x + fw, bar.y + 6, 10, UI_GRAY_BLACK, fb);
    }
    char t_cur[16], t_tot[16];
    fmt_mmss(t_cur, sizeof(t_cur), st->position_ms);
    fmt_mmss(t_tot, sizeof(t_tot), st->duration_ms);
    ui_text(fb, 54, 536, 19, t_cur, EPD_DRAW_ALIGN_LEFT, false);
    ui_text(fb, 630, 536, 19, t_tot, EPD_DRAW_ALIGN_RIGHT, false);

    /* Transport row */
    const char *rep_lbl = st->repeat == METALIO_AUDIO_REPEAT_ONE ? "Lặp 1"
                        : st->repeat == METALIO_AUDIO_REPEAT_SHUFFLE ? "Trộn" : "Lặp tất";
    ui_draw_button(fb, (EpdRect){36, 586, 110, 76}, rep_lbl, false);

    EpdRect b_prev = {160, 586, 98, 76};
    ui_fill_round_rect(fb, b_prev, 20, UI_GRAY_WHITE);
    ui_draw_round_rect(fb, b_prev, 20, UI_GRAY_BLACK);
    draw_prev_icon(fb, b_prev.x + b_prev.width / 2, b_prev.y + b_prev.height / 2, UI_GRAY_BLACK);

    EpdRect b_play = {272, 578, 140, 92};
    ui_fill_round_rect(fb, b_play, 46, UI_GRAY_BLACK);
    if (st->state == METALIO_AUDIO_PLAYING) {
        draw_pause_icon(fb, b_play.x + b_play.width / 2, b_play.y + b_play.height / 2, 28, UI_GRAY_WHITE);
    } else {
        draw_play_icon(fb, b_play.x + b_play.width / 2, b_play.y + b_play.height / 2, 28, UI_GRAY_WHITE);
    }

    EpdRect b_next = {426, 586, 98, 76};
    ui_fill_round_rect(fb, b_next, 20, UI_GRAY_WHITE);
    ui_draw_round_rect(fb, b_next, 20, UI_GRAY_BLACK);
    draw_next_icon(fb, b_next.x + b_next.width / 2, b_next.y + b_next.height / 2, UI_GRAY_BLACK);

    char timer_lbl[24];
    if (st->sleep_remaining_sec > 0) {
        snprintf(timer_lbl, sizeof(timer_lbl), "%up", (unsigned)((st->sleep_remaining_sec + 59u) / 60u));
    } else {
        snprintf(timer_lbl, sizeof(timer_lbl), "Hẹn tắt");
    }
    ui_draw_button(fb, (EpdRect){538, 586, 110, 76}, timer_lbl, st->sleep_remaining_sec > 0);

    /* Volume control row */
    char vol_lbl[40];
    snprintf(vol_lbl, sizeof(vol_lbl), "Âm lượng: %u%%", (unsigned)st->volume);
    ui_text(fb, 36, 700, 21, vol_lbl, EPD_DRAW_ALIGN_LEFT, false);
    ui_draw_button(fb, (EpdRect){36, 736, 76, 56}, "−", false);
    EpdRect vbar = {128, 758, 428, 12};
    ui_fill_round_rect(fb, vbar, 6, 0xD0);
    int vw = (int)st->volume * vbar.width / 100;
    if (vw > 4) ui_fill_round_rect(fb, (EpdRect){vbar.x, vbar.y, vw, vbar.height}, 6, UI_GRAY_BLACK);
    epd_fill_circle(vbar.x + vw, vbar.y + 6, 11, UI_GRAY_BLACK, fb);
    ui_draw_button(fb, (EpdRect){572, 736, 76, 56}, "+", false);

    /* Output mode selector (Speaker / BT Headphones / BT Speaker RX) */
    ui_text(fb, 36, 822, 21, "Đầu ra âm thanh (BH1098G):", EPD_DRAW_ALIGN_LEFT, false);
    ui_draw_button(fb, (EpdRect){36, 858, 194, 64}, "Loa ngoài", st->output == METALIO_AUDIO_OUT_SPEAKER);
    ui_draw_button(fb, (EpdRect){245, 858, 194, 64}, "Tai nghe BT", st->output == METALIO_AUDIO_OUT_BT_TX);
    ui_draw_button(fb, (EpdRect){454, 858, 194, 64}, "Loa BT RX", st->output == METALIO_AUDIO_OUT_BT_RX);

    /* Bottom quick actions */
    ui_draw_button(fb, (EpdRect){36, 948, 296, 72}, "Danh sách nhạc", false);
    ui_draw_button(fb, (EpdRect){352, 948, 296, 72}, "Ghép tai nghe BT", false);

    if (st->message[0]) {
        ui_text_vc(fb, 342, 1054, 20, st->message, EPD_DRAW_ALIGN_CENTER, false);
    } else {
        ui_text_vc(fb, 342, 1054, 19, "Thoát trang vẫn phát nhạc nền khi đọc sách", EPD_DRAW_ALIGN_CENTER, false);
    }
    if (st->bt_connected && st->bt_connected_name[0]) {
        char btinfo[96];
        snprintf(btinfo, sizeof(btinfo), "Bluetooth: %s", st->bt_connected_name);
        fit_label(btinfo, sizeof(btinfo), 19, 600);
        ui_text_vc(fb, 342, 1094, 19, btinfo, EPD_DRAW_ALIGN_CENTER, false);
    }
}

static void render(app_ctx_t *ctx, uint8_t *fb) {
    (void)ctx;
    metalio_audio_status_t st;
    metalio_audio_get_status(&st);
    s_last_drawn_sec = st.position_ms / 1000u;
    s_last_bt_scanning = st.bt_scanning;
    s_last_state = st.state;

    if (s_view == MUSIC_VIEW_POCKET) render_pocket(fb, &st);
    else if (s_view == MUSIC_VIEW_LIST) render_list(fb, &st);
    else if (s_view == MUSIC_VIEW_BT) render_bt(fb, &st);
    else render_player(fb, &st);
}

static void on_enter(app_ctx_t *ctx) {
    (void)ctx;
    metalio_audio_init();
    s_view = MUSIC_VIEW_PLAYER;
    s_last_tick_ms = 0;
    s_last_unlock_tap_ms = 0;
    scan_library();
    if (s_req_path[0]) {
        (void)metalio_audio_play_file(s_req_path);
        s_req_path[0] = '\0';
    }
}

static void on_media_lost(app_ctx_t *ctx) {
    (void)ctx;
    metalio_audio_on_media_lost();
    s_item_count = 0;
}

static app_redraw_t on_key(app_ctx_t *ctx, int key) {
    if (key == UI_KEY_1) {
        metalio_audio_adjust_volume(-10);
        return APP_REDRAW_PAGE;
    }
    if (key == UI_KEY_3) {
        metalio_audio_adjust_volume(10);
        return APP_REDRAW_PAGE;
    }
    if (key == UI_KEY_2) {
        if (s_view == MUSIC_VIEW_POCKET) return APP_REDRAW_NONE;
        ctx->request_app = app_home_page();
        return APP_REDRAW_NONE;
    }
    return APP_REDRAW_NONE;
}

static app_redraw_t on_tick(app_ctx_t *ctx) {
    if (ctx->now_ms - s_last_tick_ms < 1000) return APP_REDRAW_NONE;
    s_last_tick_ms = ctx->now_ms;
    metalio_audio_status_t st;
    metalio_audio_get_status(&st);
    if (s_view == MUSIC_VIEW_BT && (st.bt_scanning || s_last_bt_scanning != st.bt_scanning)) {
        return APP_REDRAW_PAGE;
    }
    if (st.state != s_last_state) return APP_REDRAW_PAGE;
    if ((s_view == MUSIC_VIEW_PLAYER || s_view == MUSIC_VIEW_POCKET) &&
        st.state == METALIO_AUDIO_PLAYING) {
        uint32_t sec = st.position_ms / 1000u;
        if (sec >= s_last_drawn_sec + 5u || sec < s_last_drawn_sec) {
            return APP_REDRAW_PAGE;
        }
    }
    return APP_REDRAW_NONE;
}

static app_redraw_t on_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (s_view == MUSIC_VIEW_POCKET) {
        if (ev->type == UI_GESTURE_TAP && ui_rect_hit((EpdRect){102, 1000, 480, 128}, ev->x0, ev->y0)) {
            if (ctx->now_ms - s_last_unlock_tap_ms <= 700) {
                s_view = MUSIC_VIEW_PLAYER;
                s_last_unlock_tap_ms = 0;
                return APP_REDRAW_PAGE;
            }
            s_last_unlock_tap_ms = ctx->now_ms;
        }
        return APP_REDRAW_NONE;
    }

    if (s_view == MUSIC_VIEW_LIST) {
        int pages = s_item_count ? (s_item_count + MUSIC_ROWS - 1) / MUSIC_ROWS : 1;
        if (ev->type == UI_GESTURE_SWIPE_L && s_list_page + 1 < pages) { ++s_list_page; return APP_REDRAW_PAGE; }
        if (ev->type == UI_GESTURE_SWIPE_R && s_list_page > 0) { --s_list_page; return APP_REDRAW_PAGE; }
        if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
        if (ev->y0 < 150 && ev->x0 < 120) { s_view = MUSIC_VIEW_PLAYER; return APP_REDRAW_PAGE; }
        if (ui_rect_hit((EpdRect){536, 84, 112, 48}, ev->x0, ev->y0)) { scan_library(); return APP_REDRAW_PAGE; }
        if (ui_rect_hit((EpdRect){36, 1084, 152, 64}, ev->x0, ev->y0) && s_list_page > 0) {
            --s_list_page; return APP_REDRAW_PAGE;
        }
        if (ui_rect_hit((EpdRect){496, 1084, 152, 64}, ev->x0, ev->y0) && s_list_page + 1 < pages) {
            ++s_list_page; return APP_REDRAW_PAGE;
        }
        for (int row = 0; row < MUSIC_ROWS; ++row) {
            int idx = s_list_page * MUSIC_ROWS + row;
            if (idx >= s_item_count) break;
            if (ui_rect_hit((EpdRect){36, 214 + row * 104, 612, 88}, ev->x0, ev->y0)) {
                (void)metalio_audio_play_file(s_items[idx].path);
                s_view = MUSIC_VIEW_PLAYER;
                return APP_REDRAW_PAGE;
            }
        }
        return APP_REDRAW_NONE;
    }

    if (s_view == MUSIC_VIEW_BT) {
        if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
        if (ev->y0 < 150 && ev->x0 < 120) { s_view = MUSIC_VIEW_PLAYER; return APP_REDRAW_PAGE; }
        if (ui_rect_hit((EpdRect){60, 266, 176, 48}, ev->x0, ev->y0)) {
            (void)metalio_audio_bt_scan_start();
            return APP_REDRAW_PAGE;
        }
        if (ui_rect_hit((EpdRect){254, 266, 176, 48}, ev->x0, ev->y0)) {
            (void)metalio_audio_bt_disconnect();
            return APP_REDRAW_PAGE;
        }
        if (ui_rect_hit((EpdRect){448, 266, 176, 48}, ev->x0, ev->y0)) {
            (void)metalio_audio_bt_forget();
            return APP_REDRAW_PAGE;
        }
        metalio_bt_device_t devs[8];
        size_t n = metalio_audio_bt_get_devices(devs, 8);
        for (size_t i = 0; i < n; ++i) {
            if (ui_rect_hit((EpdRect){36, 404 + (int)i * 86, 612, 74}, ev->x0, ev->y0)) {
                (void)metalio_audio_bt_connect(devs[i].addr, devs[i].name);
                return APP_REDRAW_PAGE;
            }
        }
        return APP_REDRAW_NONE;
    }

    /* Main player view */
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    if (ev->y0 < 150 && ev->x0 < 120) {
        ctx->request_return = true;
        return APP_REDRAW_NONE;
    }
    if (ui_rect_hit((EpdRect){534, 84, 114, 48}, ev->x0, ev->y0)) {
        s_view = MUSIC_VIEW_POCKET;
        s_last_unlock_tap_ms = 0;
        return APP_REDRAW_FULL;
    }
    /* Seek bar tap */
    if (ui_rect_hit((EpdRect){44, 496, 596, 48}, ev->x0, ev->y0)) {
        metalio_audio_status_t st;
        metalio_audio_get_status(&st);
        if (st.duration_ms > 0) {
            int rel = ev->x0 - 54;
            if (rel < 0) rel = 0;
            if (rel > 576) rel = 576;
            uint32_t target = (uint32_t)((uint64_t)rel * st.duration_ms / 576u);
            (void)metalio_audio_seek_ms(target);
            return APP_REDRAW_PAGE;
        }
    }
    /* Transport controls */
    if (ui_rect_hit((EpdRect){36, 586, 110, 76}, ev->x0, ev->y0)) {
        metalio_audio_set_repeat((metalio_audio_repeat_t)((metalio_audio_repeat() + 1) % 3));
        return APP_REDRAW_PAGE;
    }
    if (ui_rect_hit((EpdRect){160, 586, 98, 76}, ev->x0, ev->y0)) {
        (void)metalio_audio_prev();
        return APP_REDRAW_PAGE;
    }
    if (ui_rect_hit((EpdRect){272, 578, 140, 92}, ev->x0, ev->y0)) {
        metalio_audio_status_t st;
        metalio_audio_get_status(&st);
        if (st.state == METALIO_AUDIO_STOPPED && st.track_count == 0 && s_item_count > 0) {
            (void)metalio_audio_play_file(s_items[0].path);
        } else {
            (void)metalio_audio_toggle_pause();
        }
        return APP_REDRAW_PAGE;
    }
    if (ui_rect_hit((EpdRect){426, 586, 98, 76}, ev->x0, ev->y0)) {
        (void)metalio_audio_next();
        return APP_REDRAW_PAGE;
    }
    if (ui_rect_hit((EpdRect){538, 586, 110, 76}, ev->x0, ev->y0)) {
        static const uint16_t steps[] = {0, 15, 30, 45, 60};
        uint16_t cur = metalio_audio_sleep_timer_minutes();
        size_t next = 0;
        for (size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); ++i) {
            if (steps[i] == cur) { next = (i + 1) % (sizeof(steps) / sizeof(steps[0])); break; }
        }
        metalio_audio_set_sleep_timer(steps[next]);
        return APP_REDRAW_PAGE;
    }
    /* Volume controls */
    if (ui_rect_hit((EpdRect){36, 736, 76, 56}, ev->x0, ev->y0)) {
        metalio_audio_adjust_volume(-10);
        return APP_REDRAW_PAGE;
    }
    if (ui_rect_hit((EpdRect){572, 736, 76, 56}, ev->x0, ev->y0)) {
        metalio_audio_adjust_volume(10);
        return APP_REDRAW_PAGE;
    }
    if (ui_rect_hit((EpdRect){120, 736, 444, 56}, ev->x0, ev->y0)) {
        int pct = (ev->x0 - 128) * 100 / 428;
        if (pct < 0) pct = 0;
        if (pct > 100) pct = 100;
        metalio_audio_set_volume((uint8_t)pct);
        return APP_REDRAW_PAGE;
    }
    /* Output mode selector */
    if (ui_rect_hit((EpdRect){36, 858, 194, 64}, ev->x0, ev->y0)) {
        (void)metalio_audio_set_output(METALIO_AUDIO_OUT_SPEAKER);
        return APP_REDRAW_PAGE;
    }
    if (ui_rect_hit((EpdRect){245, 858, 194, 64}, ev->x0, ev->y0)) {
        (void)metalio_audio_set_output(METALIO_AUDIO_OUT_BT_TX);
        return APP_REDRAW_PAGE;
    }
    if (ui_rect_hit((EpdRect){454, 858, 194, 64}, ev->x0, ev->y0)) {
        (void)metalio_audio_set_output(METALIO_AUDIO_OUT_BT_RX);
        return APP_REDRAW_PAGE;
    }
    /* Subviews */
    if (ui_rect_hit((EpdRect){36, 948, 296, 72}, ev->x0, ev->y0)) {
        scan_library();
        s_view = MUSIC_VIEW_LIST;
        return APP_REDRAW_PAGE;
    }
    if (ui_rect_hit((EpdRect){352, 948, 296, 72}, ev->x0, ev->y0)) {
        s_view = MUSIC_VIEW_BT;
        return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}

static bool menu_handle_enabled(app_ctx_t *ctx) { (void)ctx; return false; }
static bool music_edge_back(app_ctx_t *ctx) { (void)ctx; return s_view == MUSIC_VIEW_PLAYER; }

const app_desc_t app_music = {
    .binary_ui = false,
    .title = "Nghe nhạc",
    .detail = "MP3 / WAV · Loa ngoài & Bluetooth",
    .enter_full = false,
    .owns_keys = true,
    .menu_handle_enabled = menu_handle_enabled,
    .edge_back_enabled = music_edge_back,
    .on_enter = on_enter,
    .on_media_lost = on_media_lost,
    .render = render,
    .on_key = on_key,
    .on_tick = on_tick,
    .on_gesture = on_gesture,
};
#endif
