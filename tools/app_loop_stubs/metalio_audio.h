/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <stdbool.h>
static inline void metalio_audio_init(void) {}
static inline bool metalio_audio_is_active(void) { return false; }
static inline void metalio_audio_on_media_lost(void) {}
static inline void metalio_audio_prepare_sleep(void) {}
