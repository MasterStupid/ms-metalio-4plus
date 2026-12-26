/*
 * SPDX-FileCopyrightText: 2026 MasterStupid
 * SPDX-License-Identifier: Apache-2.0
 *
 * Metalio E-Ink 4 Plus (ESP32-S31) audio & Bluetooth music engine:
 *   - BH1098G control on UART1 (TX=GPIO39, RX=GPIO38 @ 115200 8N1)
 *   - I2S0 slave stream (BCLK=GPIO42, WS=GPIO43, DOUT=GPIO44, 16 kHz, 32-bit stereo slots)
 *   - NS4150B speaker amplifier on FCA9555 P0.4 via atomic metalio_io_set(4, ...)
 *   - MP3 (dr_mp3) & WAV streaming from SD card with PSRAM buffers & background FreeRTOS task
 */
#include "metalio_audio.h"

#include <ctype.h>
#include <dirent.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "driver/i2s_std.h"
#include "driver/uart.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "metalio_hw.h"
#include "nvs.h"

static const char *TAG = "metalio_audio";

#define AUDIO_UART_NUM       UART_NUM_1
#define AUDIO_UART_RX_GPIO   38
#define AUDIO_UART_TX_GPIO   39
#define AUDIO_UART_BAUD      115200

#define AUDIO_I2S_NUM        I2S_NUM_0
#define AUDIO_I2S_BCLK_GPIO  42
#define AUDIO_I2S_WS_GPIO    43
#define AUDIO_I2S_DOUT_GPIO  44
#define AUDIO_AMP_IOE_PIN    4u  /* FCA9555 P0.4 = NS4150B PA enable (never touch P0.1!) */

#define AUDIO_NVS_NS         "mstupid_aud"
#define AUDIO_TASK_STACK     6144
#define AUDIO_TASK_PRIO      6
#define AUDIO_BT_TASK_STACK  4096

#define BH_RETRIES           3
#define BH_SETTLE_MS         700
#define BH_ACK_TIMEOUT_MS    1200

typedef enum {
    CMD_NONE = 0,
    CMD_OPEN_INDEX,
    CMD_SEEK,
    CMD_STOP,
} audio_cmd_t;

static SemaphoreHandle_t s_lock;
static SemaphoreHandle_t s_uart_lock;
static bool s_inited;
static bool s_uart_ready;
static bool s_i2s_enabled;
static i2s_chan_handle_t s_tx_chan;
static int s_bh_mode_hw; /* 0 = unknown/unconfigured, 1/2/3 = active BH1098G mode */

static TaskHandle_t s_play_task;
static TaskHandle_t s_bt_task;

static char (*s_playlist)[METALIO_AUDIO_PATH_MAX];
static uint16_t s_track_count;
static uint16_t s_track_index;

static metalio_audio_status_t s_st;
static atomic_uint_fast8_t s_vol = 65;
static atomic_bool s_paused = false;
static atomic_bool s_stop_flag = false;
static atomic_int s_pending_cmd = CMD_NONE;
static atomic_int s_pending_index = 0;
static atomic_uint_fast32_t s_pending_seek_ms = 0;
static int64_t s_sleep_deadline_us;
static uint16_t s_sleep_minutes;

static metalio_bt_device_t s_bt_devices[METALIO_BT_MAX_DEVICES];
static size_t s_bt_device_count;
static uint32_t s_rng = 0x5A17C3u;

static void *psram_alloc(size_t n) {
    void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : malloc(n);
}

static void *psram_realloc(void *ptr, size_t n) {
    void *p = heap_caps_realloc(ptr, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : realloc(ptr, n);
}

static void psram_free(void *ptr) {
    free(ptr);
}

static int64_t now_ms(void) {
    return esp_timer_get_time() / 1000;
}

static void copy_str(char *dst, size_t cap, const char *src) {
    if (!dst || !cap) return;
    if (!src) { dst[0] = '\0'; return; }
    snprintf(dst, cap, "%s", src);
}

static void set_pa(bool on) {
    esp_err_t err = metalio_io_set(AUDIO_AMP_IOE_PIN, on);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "NS4150B PA(%d) err=%s", on ? 1 : 0, esp_err_to_name(err));
    }
}

static void save_prefs(void) {
    nvs_handle_t h = 0;
    if (nvs_open(AUDIO_NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    (void)nvs_set_u8(h, "vol", (uint8_t)atomic_load(&s_vol));
    (void)nvs_set_u8(h, "rep", (uint8_t)s_st.repeat);
    if (s_st.bt_connected_addr[0]) {
        (void)nvs_set_str(h, "bt_addr", s_st.bt_connected_addr);
        (void)nvs_set_str(h, "bt_name", s_st.bt_connected_name);
    }
    (void)nvs_commit(h);
    nvs_close(h);
}

static esp_err_t ensure_uart(void) {
    if (s_uart_ready) return ESP_OK;
    uart_config_t cfg = {
        .baud_rate = AUDIO_UART_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    esp_err_t err = uart_driver_install(AUDIO_UART_NUM, 1024, 0, 0, NULL, 0);
    if (err != ESP_OK) return err;
    err = uart_param_config(AUDIO_UART_NUM, &cfg);
    if (err == ESP_OK) {
        err = uart_set_pin(AUDIO_UART_NUM, AUDIO_UART_TX_GPIO, AUDIO_UART_RX_GPIO,
                           UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    }
    if (err != ESP_OK) {
        uart_driver_delete(AUDIO_UART_NUM);
        return err;
    }
    s_uart_ready = true;
    return ESP_OK;
}

static bool uart_wait_token(const char *expect_ok, const char *expect_fail,
                            int timeout_ms, bool collect_bt) {
    char line[128];
    size_t len = 0;
    bool overflow = false;
    int64_t deadline = now_ms() + timeout_ms;
    while (now_ms() < deadline) {
        uint8_t ch = 0;
        int got = uart_read_bytes(AUDIO_UART_NUM, &ch, 1, pdMS_TO_TICKS(20));
        if (got <= 0) continue;
        if (ch == '\r' || ch == '\n') {
            line[len] = '\0';
            if (!overflow && len > 0) {
                ESP_LOGD(TAG, "BH1098G RX: %s", line);
                if (collect_bt) {
                    metalio_bt_device_t dev;
                    if (metalio_bh_parse_bt_line(line, &dev) && s_lock &&
                        xSemaphoreTake(s_lock, pdMS_TO_TICKS(50)) == pdTRUE) {
                        bool dup = false;
                        for (size_t i = 0; i < s_bt_device_count; ++i) {
                            if (!strcmp(s_bt_devices[i].addr, dev.addr)) { dup = true; break; }
                        }
                        if (!dup && s_bt_device_count < METALIO_BT_MAX_DEVICES) {
                            s_bt_devices[s_bt_device_count++] = dev;
                        }
                        xSemaphoreGive(s_lock);
                    }
                }
                if (expect_ok && strstr(line, expect_ok)) return true;
                if (expect_fail && strstr(line, expect_fail)) return false;
            }
            len = 0;
            overflow = false;
        } else if (ch >= 32 && ch < 127) {
            if (len + 1 < sizeof(line)) line[len++] = (char)ch;
            else overflow = true;
        }
    }
    return false;
}

static esp_err_t bh_switch_mode(metalio_audio_out_t mode) {
    if (!s_uart_lock) return ESP_ERR_INVALID_STATE;
    if (xSemaphoreTake(s_uart_lock, pdMS_TO_TICKS(4000)) != pdTRUE) return ESP_ERR_TIMEOUT;

    if (s_bh_mode_hw == (int)mode) {
        xSemaphoreGive(s_uart_lock);
        return ESP_OK;
    }

    esp_err_t err = ensure_uart();
    if (err != ESP_OK) {
        xSemaphoreGive(s_uart_lock);
        return err;
    }

    set_pa(false);
    const char *pre_cmd = "AT+RX=2\r\n";
    const char *mode_cmd = "AT+MODE=1\r\n";
    const char *ack = "SET MODE 1";
    if (mode == METALIO_AUDIO_OUT_BT_TX) {
        pre_cmd = "AT+TX=1\r\n";
        mode_cmd = "AT+MODE=2\r\n";
        ack = "SET MODE 2";
    } else if (mode == METALIO_AUDIO_OUT_BT_RX) {
        pre_cmd = "AT+RX=1\r\n";
        mode_cmd = "AT+MODE=3\r\n";
        ack = "SET MODE 3";
    }

    bool ok = false;
    for (int attempt = 0; attempt < BH_RETRIES && !ok; ++attempt) {
        uart_flush_input(AUDIO_UART_NUM);
        uart_write_bytes(AUDIO_UART_NUM, pre_cmd, strlen(pre_cmd));
        uart_wait_tx_done(AUDIO_UART_NUM, pdMS_TO_TICKS(100));
        vTaskDelay(pdMS_TO_TICKS(BH_SETTLE_MS));
        uart_flush_input(AUDIO_UART_NUM);
        uart_write_bytes(AUDIO_UART_NUM, mode_cmd, strlen(mode_cmd));
        uart_wait_tx_done(AUDIO_UART_NUM, pdMS_TO_TICKS(100));
        ok = uart_wait_token(ack, "ERROR", BH_ACK_TIMEOUT_MS, false);
    }

    if (ok) {
        s_bh_mode_hw = (int)mode;
        ESP_LOGI(TAG, "BH1098G mode %d active", (int)mode);
    } else {
        /* Even if ACK was missed on some module revs, allow speaker mode attempt safely. */
        s_bh_mode_hw = (int)mode;
        ESP_LOGW(TAG, "BH1098G mode %d ACK timeout; continuing", (int)mode);
    }

    xSemaphoreGive(s_uart_lock);
    return ESP_OK;
}

static esp_err_t ensure_i2s(void) {
    if (s_tx_chan) return ESP_OK;
    i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(AUDIO_I2S_NUM, I2S_ROLE_SLAVE);
    chan.auto_clear = true;
    esp_err_t err = i2s_new_channel(&chan, &s_tx_chan, NULL);
    if (err != ESP_OK) {
        s_tx_chan = NULL;
        return err;
    }
    i2s_std_config_t std = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(METALIO_AUDIO_OUT_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
            I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = AUDIO_I2S_BCLK_GPIO,
            .ws = AUDIO_I2S_WS_GPIO,
            .dout = AUDIO_I2S_DOUT_GPIO,
            .din = I2S_GPIO_UNUSED,
            .invert_flags = {.mclk_inv = false, .bclk_inv = false, .ws_inv = false},
        },
    };
    err = i2s_channel_init_std_mode(s_tx_chan, &std);
    if (err != ESP_OK) {
        i2s_del_channel(s_tx_chan);
        s_tx_chan = NULL;
        return err;
    }
    return ESP_OK;
}

static esp_err_t i2s_start(void) {
    esp_err_t err = ensure_i2s();
    if (err != ESP_OK) return err;
    if (!s_i2s_enabled) {
        err = i2s_channel_enable(s_tx_chan);
        if (err == ESP_OK) s_i2s_enabled = true;
    }
    return err;
}

static void i2s_stop(void) {
    if (s_tx_chan && s_i2s_enabled) {
        (void)i2s_channel_disable(s_tx_chan);
        s_i2s_enabled = false;
    }
}

static bool i2s_write_chunk(const void *data, size_t bytes) {
    const uint8_t *p = (const uint8_t *)data;
    while (bytes > 0 && !atomic_load(&s_stop_flag) && atomic_load(&s_pending_cmd) == CMD_NONE) {
        size_t written = 0;
        esp_err_t err = i2s_channel_write(s_tx_chan, p, bytes, &written, 150);
        if (err != ESP_OK || written == 0 || written > bytes) {
            return false;
        }
        p += written;
        bytes -= written;
    }
    return true;
}

static int cmp_paths(const void *a, const void *b) {
    return strcasecmp((const char *)a, (const char *)b);
}

static bool ensure_playlist_mem(void) {
    if (!s_playlist) {
        s_playlist = (char (*)[METALIO_AUDIO_PATH_MAX])psram_alloc(
            METALIO_AUDIO_MAX_PLAYLIST * METALIO_AUDIO_PATH_MAX);
    }
    return s_playlist != NULL;
}

static size_t scan_dir_tracks(const char *dir, const char *target_path, size_t *target_idx) {
    if (target_idx) *target_idx = 0;
    if (!dir || !ensure_playlist_mem()) return 0;
    DIR *d = opendir(dir);
    if (!d) return 0;
    size_t n = 0;
    struct dirent *e;
    while (n < METALIO_AUDIO_MAX_PLAYLIST && (e = readdir(d)) != NULL) {
        if (!e->d_name[0] || e->d_name[0] == '.') continue;
        if (!metalio_audio_is_supported_ext(e->d_name)) continue;
        char full[METALIO_AUDIO_PATH_MAX];
        if (snprintf(full, sizeof(full), "%s/%s", dir, e->d_name) >= (int)sizeof(full)) continue;
        struct stat st;
        if (stat(full, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        memcpy(s_playlist[n], full, sizeof(full));
        ++n;
    }
    closedir(d);
    if (n > 1) qsort(s_playlist, n, METALIO_AUDIO_PATH_MAX, cmp_paths);
    if (target_path && target_idx) {
        for (size_t i = 0; i < n; ++i) {
            if (!strcmp(s_playlist[i], target_path)) {
                *target_idx = i;
                break;
            }
        }
    }
    return n;
}

static uint16_t pick_next_track(uint16_t cur, uint16_t count, metalio_audio_repeat_t rep, int dir) {
    if (count == 0) return 0;
    if (rep == METALIO_AUDIO_REPEAT_ONE && dir == 0) return cur;
    if (rep == METALIO_AUDIO_REPEAT_SHUFFLE && count > 1) {
        s_rng = s_rng * 1664525u + 1013904223u;
        uint16_t next = (uint16_t)((s_rng >> 16) % count);
        if (next == cur) next = (uint16_t)((cur + 1u) % count);
        return next;
    }
    if (dir < 0) return cur == 0 ? (uint16_t)(count - 1u) : (uint16_t)(cur - 1u);
    return (uint16_t)((cur + 1u) % count);
}

static void audio_worker_task(void *arg) {
    (void)arg;
    int16_t *pcm = (int16_t *)psram_alloc(1024 * 2 * sizeof(int16_t));
    int32_t *slots = (int32_t *)psram_alloc(512 * 2 * sizeof(int32_t));
    if (!pcm || !slots) {
        if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
            s_st.state = METALIO_AUDIO_ERROR;
            copy_str(s_st.message, sizeof(s_st.message), "Thiếu PSRAM cho bộ phát nhạc");
            xSemaphoreGive(s_lock);
        }
        psram_free(pcm);
        psram_free(slots);
        s_play_task = NULL;
        vTaskDelete(NULL);
        return;
    }

    metalio_decoder_t *dec = NULL;
    metalio_resampler_t rs;
    bool pa_on = false;

    while (!atomic_load(&s_stop_flag)) {
        /* Check sleep timer expiry */
        if (s_sleep_deadline_us > 0 && esp_timer_get_time() >= s_sleep_deadline_us) {
            s_sleep_deadline_us = 0;
            s_sleep_minutes = 0;
            atomic_store(&s_paused, true);
            if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
                s_st.state = METALIO_AUDIO_PAUSED;
                s_st.sleep_remaining_sec = 0;
                copy_str(s_st.message, sizeof(s_st.message), "Đã dừng theo hẹn giờ ngủ");
                xSemaphoreGive(s_lock);
            }
        }

        int cmd = atomic_exchange(&s_pending_cmd, CMD_NONE);
        if (cmd == CMD_STOP) break;

        if (cmd == CMD_OPEN_INDEX || !dec) {
            int idx = (cmd == CMD_OPEN_INDEX) ? atomic_load(&s_pending_index) : (int)s_track_index;
            if (dec) {
                metalio_decoder_close(dec);
                dec = NULL;
            }
            char path[METALIO_AUDIO_PATH_MAX] = {0};
            metalio_audio_out_t out_mode = METALIO_AUDIO_OUT_SPEAKER;
            if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(200)) == pdTRUE) {
                if (s_track_count == 0 || !s_playlist) {
                    s_st.state = METALIO_AUDIO_STOPPED;
                    xSemaphoreGive(s_lock);
                    break;
                }
                if (idx < 0) idx = (int)s_track_count - 1;
                if (idx >= (int)s_track_count) idx = 0;
                s_track_index = (uint16_t)idx;
                s_st.track_index = s_track_index;
                s_st.track_count = s_track_count;
                copy_str(path, sizeof(path), s_playlist[s_track_index]);
                out_mode = s_st.output;
                xSemaphoreGive(s_lock);
            }

            if (out_mode == METALIO_AUDIO_OUT_BT_RX) out_mode = METALIO_AUDIO_OUT_SPEAKER;
            (void)bh_switch_mode(out_mode);
            if (i2s_start() != ESP_OK) {
                if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
                    s_st.state = METALIO_AUDIO_ERROR;
                    copy_str(s_st.message, sizeof(s_st.message), "Khởi tạo I2S âm thanh thất bại");
                    xSemaphoreGive(s_lock);
                }
                break;
            }

            dec = metalio_decoder_open(path, psram_alloc, psram_realloc, psram_free);
            if (!dec) {
                if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
                    s_st.state = METALIO_AUDIO_ERROR;
                    copy_str(s_st.message, sizeof(s_st.message), "Không đọc được tệp nhạc");
                    xSemaphoreGive(s_lock);
                }
                break;
            }

            metalio_resampler_init(&rs, metalio_decoder_sample_rate(dec), METALIO_AUDIO_OUT_RATE);
            if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
                s_st.state = atomic_load(&s_paused) ? METALIO_AUDIO_PAUSED : METALIO_AUDIO_PLAYING;
                s_st.position_ms = 0;
                s_st.duration_ms = metalio_decoder_duration_ms(dec);
                s_st.sample_rate = metalio_decoder_sample_rate(dec);
                s_st.is_mp3 = metalio_decoder_is_mp3(dec);
                copy_str(s_st.path, sizeof(s_st.path), path);
                copy_str(s_st.title, sizeof(s_st.title), metalio_decoder_title(dec));
                copy_str(s_st.artist, sizeof(s_st.artist), metalio_decoder_artist(dec));
                s_st.message[0] = '\0';
                xSemaphoreGive(s_lock);
            }

            /* Prime silence before enabling NS4150B speaker PA to prevent pop. */
            memset(slots, 0, 256 * 2 * sizeof(int32_t));
            (void)i2s_write_chunk(slots, 256 * 2 * sizeof(int32_t));
            bool want_pa = (out_mode == METALIO_AUDIO_OUT_SPEAKER) && !atomic_load(&s_paused);
            if (want_pa != pa_on) {
                set_pa(want_pa);
                pa_on = want_pa;
            }
        } else if (cmd == CMD_SEEK && dec) {
            uint32_t target = atomic_load(&s_pending_seek_ms);
            if (metalio_decoder_seek_ms(dec, target)) {
                metalio_resampler_init(&rs, metalio_decoder_sample_rate(dec), METALIO_AUDIO_OUT_RATE);
                if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(50)) == pdTRUE) {
                    s_st.position_ms = metalio_decoder_position_ms(dec);
                    xSemaphoreGive(s_lock);
                }
            }
        }

        if (atomic_load(&s_paused)) {
            if (pa_on) {
                set_pa(false);
                pa_on = false;
            }
            vTaskDelay(pdMS_TO_TICKS(40));
            continue;
        }

        bool want_pa = (s_st.output == METALIO_AUDIO_OUT_SPEAKER);
        if (want_pa != pa_on) {
            set_pa(want_pa);
            pa_on = want_pa;
        }

        int got = metalio_decoder_read_s16(dec, pcm, 512);
        if (got <= 0) {
            /* Track finished: advance automatically according to repeat mode. */
            uint16_t next = 0;
            if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
                next = pick_next_track(s_track_index, s_track_count, s_st.repeat, 0);
                xSemaphoreGive(s_lock);
            }
            atomic_store(&s_pending_index, (int)next);
            atomic_store(&s_pending_cmd, CMD_OPEN_INDEX);
            continue;
        }

        uint16_t ch = metalio_decoder_channels(dec);
        uint8_t vol = (uint8_t)atomic_load(&s_vol);
        size_t offset = 0;
        while (offset < (size_t)got && !atomic_load(&s_stop_flag) &&
               !atomic_load(&s_paused) && atomic_load(&s_pending_cmd) == CMD_NONE) {
            size_t consumed = 0;
            size_t out_frames = metalio_resampler_process_i2s32(
                &rs, pcm + offset * ch, (size_t)got - offset, ch, vol,
                slots, 512, &consumed);
            if (out_frames > 0) {
                if (!i2s_write_chunk(slots, out_frames * 2u * sizeof(int32_t))) {
                    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(50)) == pdTRUE) {
                        copy_str(s_st.message, sizeof(s_st.message), "Chờ đồng hồ I2S từ BH1098G");
                        xSemaphoreGive(s_lock);
                    }
                    vTaskDelay(pdMS_TO_TICKS(100));
                    break;
                }
            }
            if (consumed == 0) break;
            offset += consumed;
        }

        if (xSemaphoreTake(s_lock, 0) == pdTRUE) {
            s_st.position_ms = metalio_decoder_position_ms(dec);
            if (s_sleep_deadline_us > 0) {
                int64_t rem = (s_sleep_deadline_us - esp_timer_get_time()) / 1000000;
                s_st.sleep_remaining_sec = rem > 0 ? (uint16_t)rem : 0;
            } else {
                s_st.sleep_remaining_sec = 0;
            }
            xSemaphoreGive(s_lock);
        }
    }

    if (pa_on) set_pa(false);
    i2s_stop();
    if (dec) metalio_decoder_close(dec);
    psram_free(pcm);
    psram_free(slots);

    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(200)) == pdTRUE) {
        if (s_st.state != METALIO_AUDIO_ERROR && s_st.output != METALIO_AUDIO_OUT_BT_RX) {
            s_st.state = METALIO_AUDIO_STOPPED;
        }
        s_play_task = NULL;
        xSemaphoreGive(s_lock);
    } else {
        s_play_task = NULL;
    }
    vTaskDelete(NULL);
}

static void bt_scan_task(void *arg) {
    (void)arg;
    (void)bh_switch_mode(METALIO_AUDIO_OUT_BT_TX);
    if (s_uart_lock && xSemaphoreTake(s_uart_lock, pdMS_TO_TICKS(2000)) == pdTRUE) {
        uart_flush_input(AUDIO_UART_NUM);
        const char *cmd = "AT+INQUIRING\r\n";
        uart_write_bytes(AUDIO_UART_NUM, cmd, strlen(cmd));
        uart_wait_tx_done(AUDIO_UART_NUM, pdMS_TO_TICKS(100));
        (void)uart_wait_token("INQ COMPLETE", "ERROR", 8000, true);
        xSemaphoreGive(s_uart_lock);
    }
    if (s_lock && xSemaphoreTake(s_lock, pdMS_TO_TICKS(200)) == pdTRUE) {
        s_st.bt_scanning = false;
        if (s_bt_device_count == 0) {
            copy_str(s_st.message, sizeof(s_st.message), "Không tìm thấy tai nghe Bluetooth");
        } else {
            snprintf(s_st.message, sizeof(s_st.message), "Tìm thấy %u thiết bị Bluetooth", (unsigned)s_bt_device_count);
        }
        s_bt_task = NULL;
        xSemaphoreGive(s_lock);
    } else {
        s_bt_task = NULL;
    }
    vTaskDelete(NULL);
}

void metalio_audio_init(void) {
    if (s_inited) return;
    s_lock = xSemaphoreCreateMutex();
    s_uart_lock = xSemaphoreCreateMutex();
    memset(&s_st, 0, sizeof(s_st));
    s_st.output = METALIO_AUDIO_OUT_SPEAKER;
    s_st.volume = 65;
    atomic_store(&s_vol, 65);

    nvs_handle_t h = 0;
    if (nvs_open(AUDIO_NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        uint8_t v = 65, r = 0;
        if (nvs_get_u8(h, "vol", &v) == ESP_OK && v <= 100) {
            s_st.volume = v;
            atomic_store(&s_vol, v);
        }
        if (nvs_get_u8(h, "rep", &r) == ESP_OK && r <= METALIO_AUDIO_REPEAT_SHUFFLE) {
            s_st.repeat = (metalio_audio_repeat_t)r;
        }
        size_t len = sizeof(s_st.bt_connected_addr);
        (void)nvs_get_str(h, "bt_addr", s_st.bt_connected_addr, &len);
        len = sizeof(s_st.bt_connected_name);
        (void)nvs_get_str(h, "bt_name", s_st.bt_connected_name, &len);
        nvs_close(h);
    }
    s_inited = true;
}

static esp_err_t ensure_worker_started(void) {
    if (s_play_task) return ESP_OK;
    atomic_store(&s_stop_flag, false);
    BaseType_t ok = xTaskCreatePinnedToCore(
        audio_worker_task, "mstupid_aud", AUDIO_TASK_STACK, NULL,
        AUDIO_TASK_PRIO, &s_play_task, 0);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t metalio_audio_set_output(metalio_audio_out_t mode) {
    metalio_audio_init();
    if (mode != METALIO_AUDIO_OUT_SPEAKER && mode != METALIO_AUDIO_OUT_BT_TX &&
        mode != METALIO_AUDIO_OUT_BT_RX) {
        return ESP_ERR_INVALID_ARG;
    }

    if (mode == METALIO_AUDIO_OUT_BT_RX) {
        metalio_audio_stop();
        esp_err_t err = bh_switch_mode(METALIO_AUDIO_OUT_BT_RX);
        if (err == ESP_OK) {
            set_pa(true);
            if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
                s_st.output = METALIO_AUDIO_OUT_BT_RX;
                s_st.state = METALIO_AUDIO_BT_RX_ACTIVE;
                copy_str(s_st.message, sizeof(s_st.message), "Đang nhận nhạc Bluetooth từ điện thoại");
                xSemaphoreGive(s_lock);
            }
        }
        return err;
    }

    /* Leaving BT RX or switching between Speaker and BT TX. */
    set_pa(false);
    esp_err_t err = bh_switch_mode(mode);
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_st.output = mode;
        if (s_st.state == METALIO_AUDIO_BT_RX_ACTIVE) s_st.state = METALIO_AUDIO_STOPPED;
        copy_str(s_st.message, sizeof(s_st.message),
                 mode == METALIO_AUDIO_OUT_SPEAKER ? "Đã chuyển sang loa ngoài"
                                                   : "Đã chuyển sang Tai nghe Bluetooth");
        xSemaphoreGive(s_lock);
    }
    return err;
}

metalio_audio_out_t metalio_audio_output(void) {
    metalio_audio_init();
    return s_st.output;
}

esp_err_t metalio_audio_play_file(const char *path) {
    metalio_audio_init();
    if (!path || !metalio_audio_is_supported_ext(path)) return ESP_ERR_INVALID_ARG;

    char dir[METALIO_AUDIO_PATH_MAX];
    const char *slash = strrchr(path, '/');
    if (slash && slash > path) {
        size_t dlen = (size_t)(slash - path);
        if (dlen >= sizeof(dir)) dlen = sizeof(dir) - 1;
        memcpy(dir, path, dlen);
        dir[dlen] = '\0';
    } else {
        copy_str(dir, sizeof(dir), "/sdcard/music");
    }

    size_t idx = 0;
    size_t count = 0;
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(300)) == pdTRUE) {
        count = scan_dir_tracks(dir, path, &idx);
        if (count == 0 && ensure_playlist_mem()) {
            copy_str(s_playlist[0], METALIO_AUDIO_PATH_MAX, path);
            count = 1;
            idx = 0;
        }
        s_track_count = (uint16_t)count;
        s_track_index = (uint16_t)idx;
        if (s_st.output == METALIO_AUDIO_OUT_BT_RX) s_st.output = METALIO_AUDIO_OUT_SPEAKER;
        xSemaphoreGive(s_lock);
    }
    if (count == 0) return ESP_ERR_NOT_FOUND;

    atomic_store(&s_paused, false);
    atomic_store(&s_pending_index, (int)idx);
    atomic_store(&s_pending_cmd, CMD_OPEN_INDEX);
    return ensure_worker_started();
}

esp_err_t metalio_audio_play_folder_index(const char *dir, size_t index) {
    metalio_audio_init();
    if (!dir) return ESP_ERR_INVALID_ARG;
    size_t count = 0;
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(300)) == pdTRUE) {
        count = scan_dir_tracks(dir, NULL, NULL);
        s_track_count = (uint16_t)count;
        if (index >= count) index = 0;
        s_track_index = (uint16_t)index;
        if (s_st.output == METALIO_AUDIO_OUT_BT_RX) s_st.output = METALIO_AUDIO_OUT_SPEAKER;
        xSemaphoreGive(s_lock);
    }
    if (count == 0) return ESP_ERR_NOT_FOUND;

    atomic_store(&s_paused, false);
    atomic_store(&s_pending_index, (int)index);
    atomic_store(&s_pending_cmd, CMD_OPEN_INDEX);
    return ensure_worker_started();
}

esp_err_t metalio_audio_toggle_pause(void) {
    metalio_audio_init();
    if (s_st.output == METALIO_AUDIO_OUT_BT_RX) return ESP_OK;
    if (!s_play_task) {
        if (s_track_count > 0) {
            atomic_store(&s_paused, false);
            atomic_store(&s_pending_index, (int)s_track_index);
            atomic_store(&s_pending_cmd, CMD_OPEN_INDEX);
            return ensure_worker_started();
        }
        return ESP_ERR_INVALID_STATE;
    }
    bool next = !atomic_load(&s_paused);
    atomic_store(&s_paused, next);
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_st.state = next ? METALIO_AUDIO_PAUSED : METALIO_AUDIO_PLAYING;
        xSemaphoreGive(s_lock);
    }
    return ESP_OK;
}

void metalio_audio_stop(void) {
    if (!s_inited) return;
    atomic_store(&s_stop_flag, true);
    atomic_store(&s_pending_cmd, CMD_STOP);
    for (int i = 0; i < 60 && s_play_task != NULL; ++i) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    set_pa(false);
    i2s_stop();
    if (s_lock && xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_st.state = METALIO_AUDIO_STOPPED;
        s_st.position_ms = 0;
        xSemaphoreGive(s_lock);
    }
}

esp_err_t metalio_audio_next(void) {
    metalio_audio_init();
    if (s_track_count == 0) return ESP_ERR_INVALID_STATE;
    uint16_t next = pick_next_track(s_track_index, s_track_count, s_st.repeat, 1);
    atomic_store(&s_paused, false);
    atomic_store(&s_pending_index, (int)next);
    atomic_store(&s_pending_cmd, CMD_OPEN_INDEX);
    return ensure_worker_started();
}

esp_err_t metalio_audio_prev(void) {
    metalio_audio_init();
    if (s_track_count == 0) return ESP_ERR_INVALID_STATE;
    uint16_t prev = pick_next_track(s_track_index, s_track_count, s_st.repeat, -1);
    atomic_store(&s_paused, false);
    atomic_store(&s_pending_index, (int)prev);
    atomic_store(&s_pending_cmd, CMD_OPEN_INDEX);
    return ensure_worker_started();
}

esp_err_t metalio_audio_seek_ms(uint32_t target_ms) {
    metalio_audio_init();
    if (!s_play_task) return ESP_ERR_INVALID_STATE;
    atomic_store(&s_pending_seek_ms, target_ms);
    atomic_store(&s_pending_cmd, CMD_SEEK);
    return ESP_OK;
}

void metalio_audio_set_volume(uint8_t pct) {
    metalio_audio_init();
    if (pct > 100) pct = 100;
    atomic_store(&s_vol, pct);
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(50)) == pdTRUE) {
        s_st.volume = pct;
        xSemaphoreGive(s_lock);
    }
    save_prefs();
}

void metalio_audio_adjust_volume(int delta) {
    int cur = (int)atomic_load(&s_vol) + delta;
    if (cur < 0) cur = 0;
    if (cur > 100) cur = 100;
    metalio_audio_set_volume((uint8_t)cur);
}

uint8_t metalio_audio_volume(void) {
    metalio_audio_init();
    return (uint8_t)atomic_load(&s_vol);
}

void metalio_audio_set_repeat(metalio_audio_repeat_t mode) {
    metalio_audio_init();
    if (mode > METALIO_AUDIO_REPEAT_SHUFFLE) mode = METALIO_AUDIO_REPEAT_ALL;
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(50)) == pdTRUE) {
        s_st.repeat = mode;
        xSemaphoreGive(s_lock);
    }
    save_prefs();
}

metalio_audio_repeat_t metalio_audio_repeat(void) {
    metalio_audio_init();
    return s_st.repeat;
}

void metalio_audio_set_sleep_timer(uint16_t minutes) {
    metalio_audio_init();
    s_sleep_minutes = minutes;
    s_sleep_deadline_us = minutes ? (esp_timer_get_time() + (int64_t)minutes * 60LL * 1000000LL) : 0;
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(50)) == pdTRUE) {
        s_st.sleep_remaining_sec = minutes ? (uint16_t)(minutes * 60u) : 0;
        xSemaphoreGive(s_lock);
    }
}

uint16_t metalio_audio_sleep_timer_minutes(void) {
    return s_sleep_minutes;
}

bool metalio_audio_is_active(void) {
    if (!s_inited) return false;
    return s_st.state == METALIO_AUDIO_PLAYING || s_st.state == METALIO_AUDIO_BT_RX_ACTIVE;
}

void metalio_audio_get_status(metalio_audio_status_t *out) {
    if (!out) return;
    metalio_audio_init();
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(50)) == pdTRUE) {
        *out = s_st;
        if (s_sleep_deadline_us > 0) {
            int64_t rem = (s_sleep_deadline_us - esp_timer_get_time()) / 1000000;
            out->sleep_remaining_sec = rem > 0 ? (uint16_t)rem : 0;
        }
        xSemaphoreGive(s_lock);
    } else {
        *out = s_st;
    }
}

void metalio_audio_on_media_lost(void) {
    if (!s_inited) return;
    metalio_audio_stop();
    if (s_lock && xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_track_count = 0;
        s_st.track_count = 0;
        copy_str(s_st.message, sizeof(s_st.message), "Đã dừng phát do tháo thẻ nhớ");
        xSemaphoreGive(s_lock);
    }
}

void metalio_audio_prepare_sleep(void) {
    if (!s_inited) return;
    if (!metalio_audio_is_active()) {
        set_pa(false);
    }
}

esp_err_t metalio_audio_bt_scan_start(void) {
    metalio_audio_init();
    if (s_bt_task != NULL) return ESP_OK;
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_bt_device_count = 0;
        s_st.bt_scanning = true;
        s_st.output = METALIO_AUDIO_OUT_BT_TX;
        copy_str(s_st.message, sizeof(s_st.message), "Đang quét tai nghe Bluetooth…");
        xSemaphoreGive(s_lock);
    }
    BaseType_t ok = xTaskCreatePinnedToCore(
        bt_scan_task, "mstupid_bt", AUDIO_BT_TASK_STACK, NULL, 5, &s_bt_task, 0);
    if (ok != pdPASS) {
        if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
            s_st.bt_scanning = false;
            xSemaphoreGive(s_lock);
        }
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

size_t metalio_audio_bt_get_devices(metalio_bt_device_t *out, size_t max_count) {
    if (!out || !max_count || !s_inited) return 0;
    size_t n = 0;
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(50)) == pdTRUE) {
        n = s_bt_device_count < max_count ? s_bt_device_count : max_count;
        memcpy(out, s_bt_devices, n * sizeof(metalio_bt_device_t));
        xSemaphoreGive(s_lock);
    }
    return n;
}

esp_err_t metalio_audio_bt_connect(const char *addr12, const char *name) {
    metalio_audio_init();
    if (!addr12 || strlen(addr12) != METALIO_BT_ADDR_LEN) return ESP_ERR_INVALID_ARG;
    esp_err_t err = bh_switch_mode(METALIO_AUDIO_OUT_BT_TX);
    if (err != ESP_OK) return err;

    bool ok = false;
    if (xSemaphoreTake(s_uart_lock, pdMS_TO_TICKS(2000)) == pdTRUE) {
        char cmd[32];
        snprintf(cmd, sizeof(cmd), "AT+CONNECT=%.12s\r\n", addr12);
        uart_flush_input(AUDIO_UART_NUM);
        uart_write_bytes(AUDIO_UART_NUM, cmd, strlen(cmd));
        uart_wait_tx_done(AUDIO_UART_NUM, pdMS_TO_TICKS(100));
        ok = uart_wait_token("CONNECT SUCCESS", "CONNECT TIMEOUT", 7000, false);
        xSemaphoreGive(s_uart_lock);
    }

    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_st.output = METALIO_AUDIO_OUT_BT_TX;
        s_st.bt_connected = ok;
        if (ok) {
            copy_str(s_st.bt_connected_addr, sizeof(s_st.bt_connected_addr), addr12);
            copy_str(s_st.bt_connected_name, sizeof(s_st.bt_connected_name),
                     (name && name[0]) ? name : addr12);
            copy_str(s_st.message, sizeof(s_st.message), "Đã kết nối tai nghe Bluetooth");
        } else {
            copy_str(s_st.message, sizeof(s_st.message), "Kết nối Bluetooth hết thời gian");
        }
        xSemaphoreGive(s_lock);
    }
    if (ok) save_prefs();
    return ok ? ESP_OK : ESP_ERR_TIMEOUT;
}

esp_err_t metalio_audio_bt_disconnect(void) {
    metalio_audio_init();
    if (s_uart_ready && s_uart_lock &&
        xSemaphoreTake(s_uart_lock, pdMS_TO_TICKS(1000)) == pdTRUE) {
        const char *cmd = "AT+DISCONNECT=1\r\n";
        uart_write_bytes(AUDIO_UART_NUM, cmd, strlen(cmd));
        uart_wait_tx_done(AUDIO_UART_NUM, pdMS_TO_TICKS(100));
        (void)uart_wait_token("REMOTE DISCON", "ERROR", 1500, false);
        xSemaphoreGive(s_uart_lock);
    }
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_st.bt_connected = false;
        copy_str(s_st.message, sizeof(s_st.message), "Đã ngắt kết nối Bluetooth");
        xSemaphoreGive(s_lock);
    }
    return ESP_OK;
}

esp_err_t metalio_audio_bt_forget(void) {
    metalio_audio_init();
    if (s_uart_ready && s_uart_lock &&
        xSemaphoreTake(s_uart_lock, pdMS_TO_TICKS(1000)) == pdTRUE) {
        const char *cmd = "AT+FACT=1\r\n";
        uart_write_bytes(AUDIO_UART_NUM, cmd, strlen(cmd));
        uart_wait_tx_done(AUDIO_UART_NUM, pdMS_TO_TICKS(100));
        (void)uart_wait_token("FACT SUCCESS", "ERROR", 2000, false);
        xSemaphoreGive(s_uart_lock);
    }
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_st.bt_connected = false;
        s_st.bt_connected_addr[0] = '\0';
        s_st.bt_connected_name[0] = '\0';
        copy_str(s_st.message, sizeof(s_st.message), "Đã xoá ghép đôi Bluetooth");
        xSemaphoreGive(s_lock);
    }
    nvs_handle_t h = 0;
    if (nvs_open(AUDIO_NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        (void)nvs_erase_key(h, "bt_addr");
        (void)nvs_erase_key(h, "bt_name");
        (void)nvs_commit(h);
        nvs_close(h);
    }
    return ESP_OK;
}
