/*
 * SPDX-FileCopyrightText: 2026 MasterStupid
 * SPDX-License-Identifier: Apache-2.0
 *
 * Board-scoped localization macro: Vietnamese on metalio47 (Mstupid),
 * original strings on pico so shared sources keep both boards cleanly isolated.
 */
#pragma once

#if KIIKO_BOARD_METALIO47
#define VI(vi_text, zh_text) vi_text
#else
#define VI(vi_text, zh_text) zh_text
#endif
