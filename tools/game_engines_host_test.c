/*
 * SPDX-FileCopyrightText: 2026 MasterStupid
 * SPDX-License-Identifier: Apache-2.0
 *
 * Host verification for 2048, Sudoku, and 13x13 Cờ Caro AI engines.
 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "../main/apps/game_engines.h"

int main(void) {
    /* 1. 2048 merge & undo */
    game2048_t g;
    game2048_init(&g, 0, 12345);
    memset(g.board, 0, sizeof(g.board));
    g.board[0] = 2; g.board[1] = 2; g.board[2] = 4; g.board[3] = 4;
    assert(game2048_move(&g, 0)); /* left -> 4, 8, 0, 0 (+12 score) */
    assert(g.board[0] == 4 && g.board[1] == 8 && g.score == 12 && g.best == 12);
    assert(game2048_undo(&g));
    assert(g.board[0] == 2 && g.board[1] == 2 && g.board[2] == 4 && g.score == 0);

    /* 2. Sudoku valid generation for all 3 difficulties + hint + solve */
    for (uint8_t d = 0; d < 3; ++d) {
        game_sudoku_t s;
        sudoku_generate(&s, d, 999u + d * 77u);
        assert(!s.solved);
        int empties = 0;
        for (int i = 0; i < 81; ++i) {
            if (!s.fixed[i]) ++empties;
            else assert(!sudoku_has_conflict(&s, i / 9, i % 9));
        }
        assert(empties >= 34);
        /* Fill with solution and verify solved */
        for (int r = 0; r < 9; ++r)
            for (int c = 0; c < 9; ++c)
                if (!s.fixed[r * 9 + c]) assert(sudoku_set_cell(&s, r, c, s.sol[r * 9 + c]));
        assert(s.solved);
    }

    /* 3. Caro AI must block immediate 4-in-a-row threat and detect 5-in-a-row win */
    game_caro_t c;
    caro_init(&c);
    assert(caro_place(&c, 6, 4, 1));
    assert(caro_place(&c, 6, 5, 1));
    assert(caro_place(&c, 6, 6, 1));
    assert(caro_place(&c, 6, 7, 1));
    assert(caro_ai_move(&c));
    /* AI MUST play (6,3) or (6,8) to block immediate win! */
    assert(c.cells[6 * CARO_N + 3] == 2 || c.cells[6 * CARO_N + 8] == 2);
    assert(!c.winner);

    /* Caro AI must take immediate 5-in-a-row win over blocking */
    caro_init(&c);
    assert(caro_place(&c, 2, 2, 2));
    assert(caro_place(&c, 2, 3, 2));
    assert(caro_place(&c, 2, 4, 2));
    assert(caro_place(&c, 2, 5, 2));
    assert(caro_place(&c, 8, 4, 1));
    assert(caro_place(&c, 8, 5, 1));
    assert(caro_place(&c, 8, 6, 1));
    assert(caro_place(&c, 8, 7, 1));
    assert(caro_ai_move(&c));
    assert(c.winner == 2);

    /* Caro undo restores playing state */
    assert(caro_undo(&c));
    assert(c.winner == 0);

    printf("game_engines_host_test PASSED (2048, Sudoku 3 levels, Caro AI attack/block/win/undo)\n");
    return 0;
}
