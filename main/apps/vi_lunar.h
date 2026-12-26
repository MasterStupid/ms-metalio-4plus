/*
 * SPDX-FileCopyrightText: 2026 MasterStupid
 * SPDX-License-Identifier: Apache-2.0
 *
 * Offline Vietnamese Lunar Calendar (Âm lịch Việt Nam, UTC+7, 1900–2100).
 * Astronomical new-moon & solar-longitude equations (Jean Meeus / Hồ Ngọc Đức
 * method) with Can Chi, 24 Tiết khí, Giờ Hoàng Đạo, and Vietnamese holidays.
 */
#pragma once

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    int solar_day;
    int solar_month;
    int solar_year;
    int lunar_day;
    int lunar_month;
    int lunar_year;
    bool is_leap;
    int jdn;
    int weekday;          /* 0 = Chủ Nhật .. 6 = Thứ Bảy */
    int year_can;         /* 0..9 */
    int year_chi;         /* 0..11 */
    int month_can;        /* 0..9 */
    int month_chi;        /* 0..11 */
    int day_can;          /* 0..9 */
    int day_chi;          /* 0..11 */
    int tiet_khi;         /* 0..23 (0 = Xuân phân .. 23 = Kinh trập) */
    uint16_t hoang_dao;   /* 12-bit mask of auspicious Chi hours (0=Tý .. 11=Hợi) */
} vi_lunar_date_t;

static inline const char *vi_lunar_can_name(int idx) {
    static const char *const k_can[10] = {
        "Giáp", "Ất", "Bính", "Đinh", "Mậu", "Kỷ", "Canh", "Tân", "Nhâm", "Quý"
    };
    idx %= 10; if (idx < 0) idx += 10;
    return k_can[idx];
}

static inline const char *vi_lunar_chi_name(int idx) {
    static const char *const k_chi[12] = {
        "Tý", "Sửu", "Dần", "Mão", "Thìn", "Tỵ",
        "Ngọ", "Mùi", "Thân", "Dậu", "Tuất", "Hợi"
    };
    idx %= 12; if (idx < 0) idx += 12;
    return k_chi[idx];
}

static inline const char *vi_lunar_weekday_name(int wd) {
    static const char *const k_wd[7] = {
        "Chủ Nhật", "Thứ Hai", "Thứ Ba", "Thứ Tư", "Thứ Năm", "Thứ Sáu", "Thứ Bảy"
    };
    wd %= 7; if (wd < 0) wd += 7;
    return k_wd[wd];
}

static inline const char *vi_lunar_weekday_short(int wd) {
    static const char *const k_wd[7] = {"CN", "T2", "T3", "T4", "T5", "T6", "T7"};
    wd %= 7; if (wd < 0) wd += 7;
    return k_wd[wd];
}

static inline const char *vi_lunar_tiet_khi_name(int idx) {
    static const char *const k_tk[24] = {
        "Xuân phân", "Thanh minh", "Cốc vũ", "Lập hạ", "Tiểu mãn", "Mang chủng",
        "Hạ chí", "Tiểu thử", "Đại thử", "Lập thu", "Xử thử", "Bạch lộ",
        "Thu phân", "Hàn lộ", "Sương giáng", "Lập đông", "Tiểu tuyết", "Đại tuyết",
        "Đông chí", "Tiểu hàn", "Đại hàn", "Lập xuân", "Vũ thủy", "Kinh trập"
    };
    idx %= 24; if (idx < 0) idx += 24;
    return k_tk[idx];
}

static inline int vi_lunar_days_in_solar_month(int month, int year) {
    static const int k_mdays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) return 30;
    if (month == 2 && ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0)) return 29;
    return k_mdays[month - 1];
}

static inline int vi_lunar_jdn(int dd, int mm, int yy) {
    int a = (14 - mm) / 12;
    int y = yy + 4800 - a;
    int m = mm + 12 * a - 3;
    int jd = dd + (153 * m + 2) / 5 + 365 * y + y / 4 - y / 100 + y / 400 - 32045;
    if (jd < 2299161) {
        jd = dd + (153 * m + 2) / 5 + 365 * y + y / 4 - 32083;
    }
    return jd;
}

static inline double vi_lunar_new_moon_jd(int k) {
    const double dr = 3.14159265358979323846 / 180.0;
    double T = (double)k / 1236.85;
    double T2 = T * T;
    double T3 = T2 * T;
    double Jd1 = 2415020.75933 + 29.53058868 * (double)k + 0.0001178 * T2 - 0.000000155 * T3;
    Jd1 += 0.00033 * sin((166.56 + 132.87 * T - 0.009173 * T2) * dr);
    double M = 359.2242 + 29.10535608 * (double)k - 0.0000333 * T2 - 0.00000347 * T3;
    double Mpr = 306.0253 + 385.81691806 * (double)k + 0.0107306 * T2 + 0.00001236 * T3;
    double F = 21.2964 + 390.67050646 * (double)k - 0.0016528 * T2 - 0.00000239 * T3;
    double C1 = (0.1734 - 0.000393 * T) * sin(M * dr) + 0.0021 * sin(2.0 * dr * M);
    C1 = C1 - 0.4068 * sin(Mpr * dr) + 0.0161 * sin(dr * 2.0 * Mpr);
    C1 = C1 - 0.0004 * sin(dr * 3.0 * Mpr);
    C1 = C1 + 0.0104 * sin(dr * 2.0 * F) - 0.0051 * sin(dr * (M + Mpr));
    C1 = C1 - 0.0074 * sin(dr * (M - Mpr)) + 0.0004 * sin(dr * (2.0 * F + M));
    C1 = C1 - 0.0004 * sin(dr * (2.0 * F - M)) - 0.0006 * sin(dr * (2.0 * F + Mpr));
    C1 = C1 + 0.0010 * sin(dr * (2.0 * F - Mpr)) + 0.0005 * sin(dr * (2.0 * Mpr + M));
    double deltat;
    if (T < -11.0) {
        deltat = 0.001 + 0.000839 * T + 0.0002261 * T2 - 0.00000845 * T3 - 0.000000081 * T * T3;
    } else {
        deltat = -0.000278 + 0.000265 * T + 0.000262 * T2;
    }
    return Jd1 + C1 - deltat;
}

static inline int vi_lunar_new_moon_day(int k, double tz_hours) {
    return (int)floor(vi_lunar_new_moon_jd(k) + 0.5 + tz_hours / 24.0);
}

static inline double vi_lunar_sun_longitude_deg(double jdn_utc) {
    const double dr = 3.14159265358979323846 / 180.0;
    double T = (jdn_utc - 2451545.0) / 36525.0;
    double T2 = T * T;
    double M = 357.52910 + 35999.05030 * T - 0.0001559 * T2 - 0.00000048 * T * T2;
    double L0 = 280.46645 + 36000.76983 * T + 0.0003032 * T2;
    double DL = (1.914600 - 0.004817 * T - 0.000014 * T2) * sin(dr * M);
    DL += (0.019993 - 0.000101 * T) * sin(dr * 2.0 * M) + 0.000290 * sin(dr * 3.0 * M);
    double L = L0 + DL;
    double omega = 125.04 - 1934.136 * T;
    L = L - 0.00569 - 0.00478 * sin(omega * dr);
    L = fmod(L, 360.0);
    if (L < 0.0) L += 360.0;
    return L;
}

static inline int vi_lunar_sun_longitude_sector(int day_number, double tz_hours) {
    double deg = vi_lunar_sun_longitude_deg((double)day_number - 0.5 - tz_hours / 24.0);
    return (int)floor(deg / 30.0);
}

static inline int vi_lunar_month11(int yy, double tz_hours) {
    int off = vi_lunar_jdn(31, 12, yy) - 2415021;
    int k = (int)floor((double)off / 29.530588853);
    int nm = vi_lunar_new_moon_day(k, tz_hours);
    int sun_long = vi_lunar_sun_longitude_sector(nm, tz_hours);
    if (sun_long >= 9) nm = vi_lunar_new_moon_day(k - 1, tz_hours);
    return nm;
}

static inline int vi_lunar_leap_offset(int a11, double tz_hours) {
    int k = (int)floor(((double)a11 - 2415021.076998695) / 29.530588853 + 0.5);
    int last = 0;
    int i = 1;
    int arc = vi_lunar_sun_longitude_sector(vi_lunar_new_moon_day(k + i, tz_hours), tz_hours);
    do {
        last = arc;
        ++i;
        arc = vi_lunar_sun_longitude_sector(vi_lunar_new_moon_day(k + i, tz_hours), tz_hours);
    } while (arc != last && i < 14);
    return i - 1;
}

static inline uint16_t vi_lunar_hoang_dao_mask(int day_chi) {
    /* Traditional Vietnamese Giờ Hoàng Đạo table indexed by day_chi % 6 */
    static const uint16_t k_masks[6] = {
        /* Tý, Ngọ:    Tý(0), Sửu(1), Mão(3), Ngọ(6), Thân(8), Dậu(9) */
        (1u << 0) | (1u << 1) | (1u << 3) | (1u << 6) | (1u << 8) | (1u << 9),
        /* Sửu, Mùi:   Dần(2), Mão(3), Tỵ(5), Thân(8), Tuất(10), Hợi(11) */
        (1u << 2) | (1u << 3) | (1u << 5) | (1u << 8) | (1u << 10) | (1u << 11),
        /* Dần, Thân:  Tý(0), Sửu(1), Thìn(4), Tỵ(5), Mùi(7), Tuất(10) */
        (1u << 0) | (1u << 1) | (1u << 4) | (1u << 5) | (1u << 7) | (1u << 10),
        /* Mão, Dậu:   Tý(0), Dần(2), Mão(3), Ngọ(6), Mùi(7), Dậu(9) */
        (1u << 0) | (1u << 2) | (1u << 3) | (1u << 6) | (1u << 7) | (1u << 9),
        /* Thìn, Tuất: Dần(2), Thìn(4), Tỵ(5), Thân(8), Dậu(9), Hợi(11) */
        (1u << 2) | (1u << 4) | (1u << 5) | (1u << 8) | (1u << 9) | (1u << 11),
        /* Tỵ, Hợi:    Sửu(1), Thìn(4), Ngọ(6), Mùi(7), Tuất(10), Hợi(11) */
        (1u << 1) | (1u << 4) | (1u << 6) | (1u << 7) | (1u << 10) | (1u << 11),
    };
    int idx = day_chi % 6;
    if (idx < 0) idx += 6;
    return k_masks[idx];
}

static inline vi_lunar_date_t vi_lunar_from_solar(int dd, int mm, int yy) {
    const double tz = 7.0; /* Vietnam UTC+7 */
    vi_lunar_date_t out = {0};
    out.solar_day = dd;
    out.solar_month = mm;
    out.solar_year = yy;
    int day_number = vi_lunar_jdn(dd, mm, yy);
    out.jdn = day_number;
    out.weekday = (day_number + 1) % 7;

    int k = (int)floor(((double)day_number - 2415021.076998695) / 29.530588853);
    int month_start = vi_lunar_new_moon_day(k + 1, tz);
    if (month_start > day_number) month_start = vi_lunar_new_moon_day(k, tz);

    int a11 = vi_lunar_month11(yy, tz);
    int b11 = a11;
    int lunar_year;
    if (a11 >= month_start) {
        lunar_year = yy;
        a11 = vi_lunar_month11(yy - 1, tz);
    } else {
        lunar_year = yy + 1;
        b11 = vi_lunar_month11(yy + 1, tz);
    }

    int lunar_day = day_number - month_start + 1;
    int diff = (int)floor((double)(month_start - a11) / 29.0);
    bool lunar_leap = false;
    int lunar_month = diff + 11;
    if (b11 - a11 > 365) {
        int leap_off = vi_lunar_leap_offset(a11, tz);
        if (diff >= leap_off) {
            lunar_month = diff + 10;
            if (diff == leap_off) lunar_leap = true;
        }
    }
    if (lunar_month > 12) lunar_month -= 12;
    if (lunar_month >= 11 && diff < 4) lunar_year -= 1;

    out.lunar_day = lunar_day;
    out.lunar_month = lunar_month;
    out.lunar_year = lunar_year;
    out.is_leap = lunar_leap;

    out.year_can = (lunar_year + 6) % 10;
    if (out.year_can < 0) out.year_can += 10;
    out.year_chi = (lunar_year + 8) % 12;
    if (out.year_chi < 0) out.year_chi += 12;
    out.month_can = (lunar_year * 12 + lunar_month + 3) % 10;
    if (out.month_can < 0) out.month_can += 10;
    out.month_chi = (lunar_month + 1) % 12;
    out.day_can = (day_number + 9) % 10;
    out.day_chi = (day_number + 1) % 12;

    double sun_deg = vi_lunar_sun_longitude_deg((double)day_number - tz / 24.0);
    out.tiet_khi = ((int)floor(sun_deg / 15.0)) % 24;
    out.hoang_dao = vi_lunar_hoang_dao_mask(out.day_chi);
    return out;
}

static inline const char *vi_lunar_holiday(const vi_lunar_date_t *d) {
    if (!d) return NULL;
    if (!d->is_leap) {
        if (d->lunar_month == 1 && d->lunar_day == 1) return "Tết Nguyên Đán";
        if (d->lunar_month == 1 && d->lunar_day == 2) return "Mùng 2 Tết";
        if (d->lunar_month == 1 && d->lunar_day == 3) return "Mùng 3 Tết";
        if (d->lunar_month == 1 && d->lunar_day == 15) return "Tết Nguyên Tiêu";
        if (d->lunar_month == 3 && d->lunar_day == 3) return "Tết Hàn Thực";
        if (d->lunar_month == 3 && d->lunar_day == 10) return "Giỗ Tổ Hùng Vương";
        if (d->lunar_month == 4 && d->lunar_day == 15) return "Lễ Phật Đản";
        if (d->lunar_month == 5 && d->lunar_day == 5) return "Tết Đoan Ngọ";
        if (d->lunar_month == 7 && d->lunar_day == 15) return "Lễ Vu Lan";
        if (d->lunar_month == 8 && d->lunar_day == 15) return "Tết Trung Thu";
        if (d->lunar_month == 10 && d->lunar_day == 10) return "Tết Cơm Mới";
        if (d->lunar_month == 12 && d->lunar_day == 23) return "Ông Công Ông Táo";
    }
    if (d->solar_month == 1 && d->solar_day == 1) return "Tết Dương Lịch";
    if (d->solar_month == 2 && d->solar_day == 14) return "Lễ Tình Nhân";
    if (d->solar_month == 3 && d->solar_day == 8) return "Quốc tế Phụ nữ";
    if (d->solar_month == 4 && d->solar_day == 30) return "Giải phóng miền Nam";
    if (d->solar_month == 5 && d->solar_day == 1) return "Quốc tế Lao động";
    if (d->solar_month == 6 && d->solar_day == 1) return "Quốc tế Thiếu nhi";
    if (d->solar_month == 9 && d->solar_day == 2) return "Quốc khánh 2/9";
    if (d->solar_month == 10 && d->solar_day == 20) return "Phụ nữ Việt Nam";
    if (d->solar_month == 11 && d->solar_day == 20) return "Nhà giáo Việt Nam";
    if (d->solar_month == 12 && d->solar_day == 25) return "Lễ Giáng Sinh";
    return NULL;
}

static inline void vi_lunar_format_hoang_dao(uint16_t mask, char *out, size_t cap) {
    if (!out || !cap) return;
    static const char *const k_hours[12] = {
        "Tý(23-1)", "Sửu(1-3)", "Dần(3-5)", "Mão(5-7)", "Thìn(7-9)", "Tỵ(9-11)",
        "Ngọ(11-13)", "Mùi(13-15)", "Thân(15-17)", "Dậu(17-19)", "Tuất(19-21)", "Hợi(21-23)"
    };
    size_t pos = 0;
    out[0] = 0;
    for (int i = 0; i < 12; ++i) {
        if (!(mask & (1u << i))) continue;
        int n = snprintf(out + pos, cap - pos, "%s%s", pos ? " · " : "", k_hours[i]);
        if (n < 0 || (size_t)n >= cap - pos) break;
        pos += (size_t)n;
    }
}
