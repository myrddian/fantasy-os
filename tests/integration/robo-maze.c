/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "factory.h"

#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

enum Command { FORWARD, BACK, LEFT, RIGHT, WAIT };

typedef struct Position {
    int cell, facing, flag;
} Position;

static const int stride[] = {-FLOOR_W, 1, FLOOR_W, -1};

static int move(const uint8_t *board, int cell, int facing)
{
    int next = cell + stride[facing];
    assert(next >= 0 && next < FLOOR_CELLS);
    return board[next] == WALL ? cell : next;
}

/* Independent reachability oracle. Every transition includes the floor's action
 * after the robot's command; pits are dead ends to require a no-reboot solution. */
static Position execute(const uint8_t *board, Position p, enum Command cmd)
{
    if (cmd == FORWARD || cmd == BACK) {
        p.cell = move(board, p.cell, (p.facing + (cmd == BACK ? 2 : 0)) % 4);
    } else if (cmd == LEFT || cmd == RIGHT) {
        p.facing = (p.facing + (cmd == LEFT ? 3 : 1)) % 4;
    }
    uint8_t tile = board[p.cell];
    if (tile >= NORTH_BELT && tile <= WEST_BELT) {
        p.cell = move(board, p.cell, tile - NORTH_BELT);
        tile = board[p.cell];
    }
    if (tile == GEAR) {
        p.facing = (p.facing + 1) % 4;
    }
    if (tile == RELAY) {
        p.flag = 1;
    }
    return p;
}

static bool has_solution(const uint8_t *board)
{
    Position queue[2 * 4 * FLOOR_CELLS];
    bool seen[2][4][FLOOR_CELLS] = {0};
    int count = 1;
    queue[0] = (Position){42, 1, 0};
    seen[0][1][42] = true;
    for (int i = 0; i < count; i++) {
        for (int cmd = FORWARD; cmd <= WAIT; cmd++) {
            Position p = execute(board, queue[i], cmd);
            if (p.flag && board[p.cell] == LIFT) {
                return true;
            }
            if (board[p.cell] != PIT && !seen[p.flag][p.facing][p.cell]) {
                seen[p.flag][p.facing][p.cell] = true;
                queue[count++] = p;
            }
        }
    }
    return false;
}

static uint32_t layout_digest(const uint8_t *board)
{
    uint32_t hash = 2166136261u;
    for (int i = 0; i < FLOOR_CELLS; i++) {
        hash = (hash ^ board[i]) * 16777619u;
    }
    return hash;
}

static void check_board(const uint8_t *board, uint32_t seed, uint32_t floor)
{
    int count[LIFT + 1] = {0};
    for (int i = 0; i < FLOOR_CELLS; i++) {
        int x = i % FLOOR_W, y = i / FLOOR_W;
        if (x == 0 || x + 1 == FLOOR_W || y == 0 || y + 1 == FLOOR_H) {
            assert(board[i] == WALL);
        }
        assert(board[i] <= LIFT);
        count[board[i]]++;
    }
    assert(board[42] == DECK);
    assert(count[RELAY] == 1 && count[LIFT] == 1);
    if (!has_solution(board)) {
        fprintf(stderr, "No factory route for seed %u floor %u\n", seed, floor);
        assert(false);
    }
}

static void generated(void)
{
    uint8_t board[FLOOR_CELLS], replay[FLOOR_CELLS];
    for (uint32_t floor = 1; floor <= 14; floor++) {
        for (uint32_t seed = 0; seed < 64; seed++) {
            factory_generate(board, seed, floor);
            check_board(board, seed, floor);
            if (floor == 1) {
                Position p = {42, 1, 0};
                for (int step = 0; step < FLOOR_W && board[p.cell] != LIFT; step++) {
                    p = execute(board, p, FORWARD);
                }
                assert(p.flag && board[p.cell] == LIFT);
            }
            factory_generate(replay, seed + 1u, floor);
            assert(memcmp(board, replay, sizeof(board)) != 0);
            factory_generate(replay, seed, floor + 1u);
            assert(memcmp(board, replay, sizeof(board)) != 0);
            factory_generate(replay, seed, floor);
            assert(memcmp(board, replay, sizeof(board)) == 0);
        }
    }
    factory_generate(board, 81, 3);
    assert(layout_digest(board) == 0x11d5d707u);
    factory_generate(board, 536870911u, 536870911u);
    check_board(board, 536870911u, 536870911u);
}

int main(void)
{
    generated();
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
