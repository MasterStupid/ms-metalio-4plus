/*
 * SPDX-FileCopyrightText: 2026 MasterStupid
 * SPDX-License-Identifier: Apache-2.0
 *
 * Background music & Bluetooth audio subsystem for Metalio E-Ink 4 Plus (ESP32-S31).
 * Drives the onboard BH1098G module (UART1 TX39/RX38 + I2S0 slave BCLK42/WS43/DOUT44)
 * and NS4150B speaker amplifier (FCA9555 P0.4) with zero overhead until activated.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "metalio_audio_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    METALIO_AUDIO_OUT_SPEAKER = 1, /* BH1098G Mode 1 + NS4150B PA */
    METALIO_AUDIO_OUT_BT_TX   = 2, /* BH1098G Mode 2: Bluetooth headphones/speaker */
    METALIO_AUDIO_OUT_BT_RX   = 3, /* BH1098G Mode 3: Receive Bluetooth audio from phone */
} metalio_audio_out_t;

typedef enum {
    METALIO_AUDIO_STOPPED = 0,
    METALIO_AUDIO_PLAYING = 1,
    METALIO_AUDIO_PAUSED  = 2,
    METALIO_AUDIO_BT_RX_ACTIVE = 3,
    METALIO_AUDIO_ERROR   = 4,
} metalio_audio_state_t;

typedef enum {
    METALIO_AUDIO_REPEAT_ALL     = 0,
    METALIO_AUDIO_REPEAT_ONE     = 1,
    METALIO_AUDIO_REPEAT_SHUFFLE = 2,
} metalio_audio_repeat_t;

#define METALIO_AUDIO_MAX_PLAYLIST 128u
#define METALIO_AUDIO_PATH_MAX     256u

typedef struct {
    metalio_audio_state_t state;
    metalio_audio_out_t output;
    metalio_audio_repeat_t repeat;
    uint8_t volume;
    uint32_t position_ms;
    uint32_t duration_ms;
    uint32_t sample_rate;
    uint16_t track_index;
    uint16_t track_count;
    uint16_t sleep_remaining_sec;
    bool is_mp3;
    bool bt_scanning;
    bool bt_connected;
    char bt_connected_addr[METALIO_BT_ADDR_LEN + 1];
    char bt_connected_name[METALIO_BT_NAME_MAX];
    char path[METALIO_AUDIO_PATH_MAX];
    char title[96];
    char artist[64];
    char message[96];
} metalio_audio_status_t;

/* Load saved volume/repeat/last BT device from NVS (lazy: touches NO UART/I2S/PA). */
void metalio_audio_init(void);

/* Output routing: Speaker (Mode 1), Bluetooth Headset TX (Mode 2), Phone BT Speaker RX (Mode 3). */
esp_err_t metalio_audio_set_output(metalio_audio_out_t mode);
metalio_audio_out_t metalio_audio_output(void);

/* Playback & playlist control (scans sibling tracks or accepts explicit playlist). */
esp_err_t metalio_audio_play_file(const char *path);
esp_err_t metalio_audio_play_folder_index(const char *dir, size_t index);
esp_err_t metalio_audio_toggle_pause(void);
void metalio_audio_stop(void);
esp_err_t metalio_audio_next(void);
esp_err_t metalio_audio_prev(void);
esp_err_t metalio_audio_seek_ms(uint32_t target_ms);

/* Volume (0..100%), repeat mode, sleep timer (0 = off). */
void metalio_audio_set_volume(uint8_t pct);
void metalio_audio_adjust_volume(int delta);
uint8_t metalio_audio_volume(void);
void metalio_audio_set_repeat(metalio_audio_repeat_t mode);
metalio_audio_repeat_t metalio_audio_repeat(void);
void metalio_audio_set_sleep_timer(uint16_t minutes);
uint16_t metalio_audio_sleep_timer_minutes(void);

/* Snapshot & lifecycle helpers for app_loop / sleep / media_lost. */
bool metalio_audio_is_active(void);
void metalio_audio_get_status(metalio_audio_status_t *out);
void metalio_audio_on_media_lost(void);
void metalio_audio_prepare_sleep(void);

/* BH1098G Bluetooth TX discovery & pairing (Mode 2). */
esp_err_t metalio_audio_bt_scan_start(void);
size_t metalio_audio_bt_get_devices(metalio_bt_device_t *out, size_t max_count);
esp_err_t metalio_audio_bt_connect(const char *addr12, const char *name);
esp_err_t metalio_audio_bt_disconnect(void);
esp_err_t metalio_audio_bt_forget(void);

#ifdef __cplusplus
}
#endif
