/*
 * SPDX-FileCopyrightText: 2026 MasterStupid
 * SPDX-License-Identifier: Apache-2.0
 *
 * Host verification for Vietnamese Lunar Calendar (UTC+7).
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../main/apps/vi_lunar.h"

int main(void) {
    /* Tết 2025: 29/01/2025 -> 1/1/2025 ÂL, Ất Tỵ, Thứ Tư */
    vi_lunar_date_t tet25 = vi_lunar_from_solar(29, 1, 2025);
    assert(tet25.lunar_day == 1 && tet25.lunar_month == 1 && tet25.lunar_year == 2025 && !tet25.is_leap);
    assert(tet25.weekday == 3);
    assert(strcmp(vi_lunar_can_name(tet25.year_can), "Ất") == 0);
    assert(strcmp(vi_lunar_chi_name(tet25.year_chi), "Tỵ") == 0);
    assert(strcmp(vi_lunar_holiday(&tet25), "Tết Nguyên Đán") == 0);

    /* Leap month 6 in 2025: 25/07/2025 -> 1/6/2025 ÂL (nhuận) */
    vi_lunar_date_t leap25 = vi_lunar_from_solar(25, 7, 2025);
    assert(leap25.lunar_day == 1 && leap25.lunar_month == 6 && leap25.lunar_year == 2025 && leap25.is_leap);

    /* Tết 2026: 17/02/2026 -> 1/1/2026 ÂL, Bính Ngọ, Thứ Ba */
    vi_lunar_date_t tet26 = vi_lunar_from_solar(17, 2, 2026);
    assert(tet26.lunar_day == 1 && tet26.lunar_month == 1 && tet26.lunar_year == 2026 && !tet26.is_leap);
    assert(tet26.weekday == 2);
    assert(strcmp(vi_lunar_can_name(tet26.year_can), "Bính") == 0);
    assert(strcmp(vi_lunar_chi_name(tet26.year_chi), "Ngọ") == 0);

    /* Giỗ Tổ Hùng Vương 2026: 26/04/2026 -> 10/3/2026 ÂL */
    vi_lunar_date_t gioto26 = vi_lunar_from_solar(26, 4, 2026);
    assert(gioto26.lunar_day == 10 && gioto26.lunar_month == 3 && gioto26.lunar_year == 2026 && !gioto26.is_leap);
    assert(strcmp(vi_lunar_holiday(&gioto26), "Giỗ Tổ Hùng Vương") == 0);

    /* Trung Thu 2026: 25/09/2026 -> 15/8/2026 ÂL */
    vi_lunar_date_t mid26 = vi_lunar_from_solar(25, 9, 2026);
    assert(mid26.lunar_day == 15 && mid26.lunar_month == 8 && mid26.lunar_year == 2026 && !mid26.is_leap);
    assert(strcmp(vi_lunar_holiday(&mid26), "Tết Trung Thu") == 0);

    /* Tết 2027: 06/02/2027 -> 1/1/2027 ÂL, Đinh Mùi, Thứ Bảy */
    vi_lunar_date_t tet27 = vi_lunar_from_solar(6, 2, 2027);
    assert(tet27.lunar_day == 1 && tet27.lunar_month == 1 && tet27.lunar_year == 2027 && !tet27.is_leap);
    assert(tet27.weekday == 6);
    assert(strcmp(vi_lunar_can_name(tet27.year_can), "Đinh") == 0);
    assert(strcmp(vi_lunar_chi_name(tet27.year_chi), "Mùi") == 0);

    /* 2023 leap month 2: 22/03/2023 -> 1/2/2023 ÂL (nhuận) */
    vi_lunar_date_t leap23 = vi_lunar_from_solar(22, 3, 2023);
    assert(leap23.lunar_day == 1 && leap23.lunar_month == 2 && leap23.lunar_year == 2023 && leap23.is_leap);

    /* Giờ Hoàng Đạo formatting must produce 6 hours */
    char hd[128] = {0};
    vi_lunar_format_hoang_dao(tet26.hoang_dao, hd, sizeof(hd));
    assert(strlen(hd) > 20);
    int bits = 0;
    for (int i = 0; i < 12; ++i) if (tet26.hoang_dao & (1u << i)) ++bits;
    assert(bits == 6);

    /* Leap year days */
    assert(vi_lunar_days_in_solar_month(2, 2024) == 29);
    assert(vi_lunar_days_in_solar_month(2, 2026) == 28);

    printf("vi_lunar_host_test PASSED (Tết 2025/2026/2027, leap months, Trung Thu, Giỗ Tổ, Hoàng Đạo)\n");
    return 0;
}
