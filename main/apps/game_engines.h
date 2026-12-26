/*
 * SPDX-FileCopyrightText: 2026 MasterStupid
 * SPDX-License-Identifier: Apache-2.0
 *
 * Pure C offline E-Ink game engines: 2048, Sudoku (3 difficulties), and
 * 13x13 Cờ Caro (Gomoku) with tactical attack/defense AI.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

static inline uint32_t game_rng_next(uint32_t *state) {
    uint32_t x = *state ? *state : 0x6D2B79F5u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

/* ==================== 2048 ==================== */
typedef struct {
    uint16_t board[16];
    uint16_t prev_board[16];
    uint32_t score;
    uint32_t prev_score;
    uint32_t best;
    uint32_t rng;
    bool can_undo;
    bool won;
    bool over;
} game2048_t;

static inline void game2048_spawn(game2048_t *g) {
    int empty[16], n = 0;
    for (int i = 0; i < 16; ++i) if (!g->board[i]) empty[n++] = i;
    if (!n) return;
    int idx = empty[game_rng_next(&g->rng) % (uint32_t)n];
    g->board[idx] = (game_rng_next(&g->rng) % 10u == 0u) ? 4u : 2u;
}

static inline bool game2048_has_moves(const game2048_t *g) {
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            uint16_t v = g->board[r * 4 + c];
            if (!v) return true;
            if (c < 3 && v == g->board[r * 4 + c + 1]) return true;
            if (r < 3 && v == g->board[(r + 1) * 4 + c]) return true;
        }
    }
    return false;
}

static inline void game2048_init(game2048_t *g, uint32_t best, uint32_t seed) {
    memset(g, 0, sizeof(*g));
    g->best = best;
    g->rng = seed ? seed : 0x2048BEEFu;
    game2048_spawn(g);
    game2048_spawn(g);
}

/* dir: 0=left, 1=right, 2=up, 3=down */
static inline bool game2048_move(game2048_t *g, int dir) {
    if (!g || dir < 0 || dir > 3) return false;
    uint16_t snapshot[16];
    memcpy(snapshot, g->board, sizeof(snapshot));
    uint32_t old_score = g->score;
    bool moved = false;

    for (int line = 0; line < 4; ++line) {
        uint16_t vals[4] = {0};
        int cnt = 0;
        for (int i = 0; i < 4; ++i) {
            int r = (dir == 0 || dir == 1) ? line : (dir == 2 ? i : 3 - i);
            int c = (dir == 2 || dir == 3) ? line : (dir == 0 ? i : 3 - i);
            uint16_t v = g->board[r * 4 + c];
            if (v) vals[cnt++] = v;
        }
        uint16_t merged[4] = {0};
        int out = 0;
        for (int i = 0; i < cnt; ++i) {
            if (i + 1 < cnt && vals[i] == vals[i + 1]) {
                uint16_t nv = (uint16_t)(vals[i] * 2u);
                merged[out++] = nv;
                g->score += nv;
                if (nv >= 2048u) g->won = true;
                ++i;
            } else {
                merged[out++] = vals[i];
            }
        }
        for (int i = 0; i < 4; ++i) {
            int r = (dir == 0 || dir == 1) ? line : (dir == 2 ? i : 3 - i);
            int c = (dir == 2 || dir == 3) ? line : (dir == 0 ? i : 3 - i);
            if (g->board[r * 4 + c] != merged[i]) moved = true;
            g->board[r * 4 + c] = merged[i];
        }
    }
    if (!moved) return false;
    memcpy(g->prev_board, snapshot, sizeof(snapshot));
    g->prev_score = old_score;
    g->can_undo = true;
    if (g->score > g->best) g->best = g->score;
    game2048_spawn(g);
    g->over = !game2048_has_moves(g);
    return true;
}

static inline bool game2048_undo(game2048_t *g) {
    if (!g || !g->can_undo) return false;
    memcpy(g->board, g->prev_board, sizeof(g->board));
    g->score = g->prev_score;
    g->can_undo = false;
    g->over = false;
    return true;
}

/* ==================== SUDOKU ==================== */
typedef struct {
    uint8_t sol[81];
    uint8_t cur[81];
    uint8_t fixed[81];
    uint8_t difficulty; /* 0=Dễ, 1=Vừa, 2=Khó */
    int8_t sel_r;
    int8_t sel_c;
    bool solved;
} game_sudoku_t;

static inline bool sudoku_has_conflict(const game_sudoku_t *s, int r, int c) {
    uint8_t v = s->cur[r * 9 + c];
    if (!v) return false;
    for (int i = 0; i < 9; ++i) {
        if (i != c && s->cur[r * 9 + i] == v) return true;
        if (i != r && s->cur[i * 9 + c] == v) return true;
    }
    int br = (r / 3) * 3, bc = (c / 3) * 3;
    for (int rr = br; rr < br + 3; ++rr)
        for (int cc = bc; cc < bc + 3; ++cc)
            if ((rr != r || cc != c) && s->cur[rr * 9 + cc] == v) return true;
    return false;
}

static inline bool sudoku_check_solved(const game_sudoku_t *s) {
    for (int r = 0; r < 9; ++r)
        for (int c = 0; c < 9; ++c)
            if (!s->cur[r * 9 + c] || sudoku_has_conflict(s, r, c)) return false;
    return true;
}

static inline void sudoku_generate(game_sudoku_t *s, uint8_t difficulty, uint32_t seed) {
    static const uint8_t k_base[81] = {
        5,3,4, 6,7,8, 9,1,2,
        6,7,2, 1,9,5, 3,4,8,
        1,9,8, 3,4,2, 5,6,7,
        8,5,9, 7,6,1, 4,2,3,
        4,2,6, 8,5,3, 7,9,1,
        7,1,3, 9,2,4, 8,5,6,
        9,6,1, 5,3,7, 2,8,4,
        2,8,7, 4,1,9, 6,3,5,
        3,4,5, 2,8,6, 1,7,9
    };
    memset(s, 0, sizeof(*s));
    s->difficulty = difficulty > 2 ? 1 : difficulty;
    s->sel_r = 4; s->sel_c = 4;
    uint32_t rng = seed ? seed : 0x50D0C0DEu;

    /* Permute digits 1..9 */
    uint8_t map[10] = {0,1,2,3,4,5,6,7,8,9};
    for (int i = 9; i > 1; --i) {
        int j = 1 + (int)(game_rng_next(&rng) % (uint32_t)i);
        uint8_t t = map[i]; map[i] = map[j]; map[j] = t;
    }
    uint8_t grid[9][9];
    for (int r = 0; r < 9; ++r)
        for (int c = 0; c < 9; ++c)
            grid[r][c] = map[k_base[r * 9 + c]];

    /* Shuffle rows within bands & cols within stacks */
    for (int b = 0; b < 3; ++b) {
        for (int k = 0; k < 4; ++k) {
            int r1 = b * 3 + (int)(game_rng_next(&rng) % 3u);
            int r2 = b * 3 + (int)(game_rng_next(&rng) % 3u);
            if (r1 != r2) {
                for (int c = 0; c < 9; ++c) {
                    uint8_t t = grid[r1][c]; grid[r1][c] = grid[r2][c]; grid[r2][c] = t;
                }
            }
            int c1 = b * 3 + (int)(game_rng_next(&rng) % 3u);
            int c2 = b * 3 + (int)(game_rng_next(&rng) % 3u);
            if (c1 != c2) {
                for (int r = 0; r < 9; ++r) {
                    uint8_t t = grid[r][c1]; grid[r][c1] = grid[r][c2]; grid[r][c2] = t;
                }
            }
        }
    }
    /* Shuffle bands & stacks */
    int b1 = (int)(game_rng_next(&rng) % 3u), b2 = (int)(game_rng_next(&rng) % 3u);
    if (b1 != b2) {
        for (int dr = 0; dr < 3; ++dr)
            for (int c = 0; c < 9; ++c) {
                uint8_t t = grid[b1 * 3 + dr][c];
                grid[b1 * 3 + dr][c] = grid[b2 * 3 + dr][c];
                grid[b2 * 3 + dr][c] = t;
            }
    }
    bool transpose = (game_rng_next(&rng) & 1u) != 0;
    for (int r = 0; r < 9; ++r)
        for (int c = 0; c < 9; ++c)
            s->sol[r * 9 + c] = transpose ? grid[c][r] : grid[r][c];

    memcpy(s->cur, s->sol, 81);
    memset(s->fixed, 1, 81);

    uint8_t order[81];
    for (int i = 0; i < 81; ++i) order[i] = (uint8_t)i;
    for (int i = 80; i > 0; --i) {
        int j = (int)(game_rng_next(&rng) % (uint32_t)(i + 1));
        uint8_t t = order[i]; order[i] = order[j]; order[j] = t;
    }
    static const int k_holes[3] = {34, 44, 52};
    int holes = k_holes[s->difficulty];
    for (int i = 0; i < holes; ++i) {
        int idx = order[i];
        s->cur[idx] = 0;
        s->fixed[idx] = 0;
    }
    for (int i = 0; i < 81; ++i) {
        if (!s->fixed[i]) { s->sel_r = (int8_t)(i / 9); s->sel_c = (int8_t)(i % 9); break; }
    }
}

static inline bool sudoku_set_cell(game_sudoku_t *s, int r, int c, uint8_t val) {
    if (!s || r < 0 || r >= 9 || c < 0 || c >= 9 || val > 9) return false;
    int idx = r * 9 + c;
    if (s->fixed[idx]) return false;
    s->cur[idx] = val;
    s->solved = sudoku_check_solved(s);
    return true;
}

static inline bool sudoku_hint(game_sudoku_t *s) {
    if (!s || s->sel_r < 0 || s->sel_c < 0) return false;
    int idx = s->sel_r * 9 + s->sel_c;
    if (s->fixed[idx]) return false;
    s->cur[idx] = s->sol[idx];
    s->solved = sudoku_check_solved(s);
    return true;
}

/* ==================== CỜ CARO 13x13 (GOMOKU AI) ==================== */
#define CARO_N 13

typedef struct {
    uint8_t cells[CARO_N * CARO_N]; /* 0=empty, 1=Player X, 2=AI O */
    uint8_t history[CARO_N * CARO_N];
    uint8_t move_count;
    uint8_t winner; /* 0=playing, 1=X, 2=O, 3=draw */
    int8_t last_r;
    int8_t last_c;
    int8_t win_r[5];
    int8_t win_c[5];
} game_caro_t;

static inline void caro_init(game_caro_t *g) {
    memset(g, 0, sizeof(*g));
    g->last_r = -1;
    g->last_c = -1;
}

static inline bool caro_check_win(game_caro_t *g, int r, int c, uint8_t player) {
    static const int dr[4] = {0, 1, 1, 1};
    static const int dc[4] = {1, 0, 1, -1};
    for (int d = 0; d < 4; ++d) {
        int cnt = 1;
        int rr = r - dr[d], cc = c - dc[d];
        while (rr >= 0 && rr < CARO_N && cc >= 0 && cc < CARO_N && g->cells[rr * CARO_N + cc] == player) {
            rr -= dr[d]; cc -= dc[d];
        }
        rr += dr[d]; cc += dc[d];
        int sr = rr, sc = cc;
        cnt = 0;
        while (rr >= 0 && rr < CARO_N && cc >= 0 && cc < CARO_N && g->cells[rr * CARO_N + cc] == player) {
            if (cnt < 5) { g->win_r[cnt] = (int8_t)rr; g->win_c[cnt] = (int8_t)cc; }
            ++cnt;
            rr += dr[d]; cc += dc[d];
        }
        if (cnt >= 5) {
            (void)sr; (void)sc;
            return true;
        }
    }
    return false;
}

static inline int caro_eval_dir(const game_caro_t *g, int r, int c, int dr, int dc, uint8_t p) {
    int count = 1, open = 0;
    int rr = r + dr, cc = c + dc;
    while (rr >= 0 && rr < CARO_N && cc >= 0 && cc < CARO_N && g->cells[rr * CARO_N + cc] == p) {
        ++count; rr += dr; cc += dc;
    }
    if (rr >= 0 && rr < CARO_N && cc >= 0 && cc < CARO_N && g->cells[rr * CARO_N + cc] == 0) ++open;
    rr = r - dr; cc = c - dc;
    while (rr >= 0 && rr < CARO_N && cc >= 0 && cc < CARO_N && g->cells[rr * CARO_N + cc] == p) {
        ++count; rr -= dr; cc -= dc;
    }
    if (rr >= 0 && rr < CARO_N && cc >= 0 && cc < CARO_N && g->cells[rr * CARO_N + cc] == 0) ++open;

    if (count >= 5) return 1000000;
    if (count == 4) return open == 2 ? 120000 : (open == 1 ? 15000 : 0);
    if (count == 3) return open == 2 ? 10000 : (open == 1 ? 1200 : 0);
    if (count == 2) return open == 2 ? 700 : (open == 1 ? 120 : 0);
    return open == 2 ? 30 : 5;
}

static inline int caro_score_cell(const game_caro_t *g, int r, int c, uint8_t p) {
    static const int dr[4] = {0, 1, 1, 1};
    static const int dc[4] = {1, 0, 1, -1};
    int total = 0;
    for (int d = 0; d < 4; ++d) total += caro_eval_dir(g, r, c, dr[d], dc[d], p);
    return total;
}

static inline bool caro_has_neighbor(const game_caro_t *g, int r, int c) {
    for (int dr = -2; dr <= 2; ++dr) {
        for (int dc = -2; dc <= 2; ++dc) {
            if (!dr && !dc) continue;
            int rr = r + dr, cc = c + dc;
            if (rr >= 0 && rr < CARO_N && cc >= 0 && cc < CARO_N && g->cells[rr * CARO_N + cc])
                return true;
        }
    }
    return false;
}

static inline bool caro_place(game_caro_t *g, int r, int c, uint8_t player) {
    if (!g || g->winner || r < 0 || r >= CARO_N || c < 0 || c >= CARO_N) return false;
    int idx = r * CARO_N + c;
    if (g->cells[idx]) return false;
    g->cells[idx] = player;
    g->history[g->move_count++] = (uint8_t)idx;
    g->last_r = (int8_t)r;
    g->last_c = (int8_t)c;
    if (caro_check_win(g, r, c, player)) {
        g->winner = player;
    } else if (g->move_count >= CARO_N * CARO_N) {
        g->winner = 3;
    }
    return true;
}

static inline bool caro_ai_move(game_caro_t *g) {
    if (!g || g->winner) return false;
    if (g->move_count == 0) return caro_place(g, CARO_N / 2, CARO_N / 2, 2);
    int best_r = -1, best_c = -1, best_score = -1;
    for (int r = 0; r < CARO_N; ++r) {
        for (int c = 0; c < CARO_N; ++c) {
            if (g->cells[r * CARO_N + c] || !caro_has_neighbor(g, r, c)) continue;
            int atk = caro_score_cell(g, r, c, 2);
            int def = caro_score_cell(g, r, c, 1);
            int center_bonus = 24 - (abs(r - CARO_N / 2) + abs(c - CARO_N / 2));
            int score;
            if (atk >= 1000000) score = 5000000;
            else if (def >= 1000000) score = 3000000;
            else score = atk * 11 / 10 + def + center_bonus;
            if (score > best_score) { best_score = score; best_r = r; best_c = c; }
        }
    }
    if (best_r < 0) return false;
    return caro_place(g, best_r, best_c, 2);
}

static inline bool caro_undo(game_caro_t *g) {
    if (!g || g->move_count == 0) return false;
    int steps = (g->winner == 1 || g->move_count == 1) ? 1 : 2;
    while (steps-- > 0 && g->move_count > 0) {
        uint8_t idx = g->history[--g->move_count];
        g->cells[idx] = 0;
    }
    g->winner = 0;
    if (g->move_count > 0) {
        uint8_t prev = g->history[g->move_count - 1];
        g->last_r = (int8_t)(prev / CARO_N);
        g->last_c = (int8_t)(prev % CARO_N);
    } else {
        g->last_r = g->last_c = -1;
    }
    return true;
}
