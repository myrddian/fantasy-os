/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "factory.h"
#include "layouts.h"

#include <string.h>

#define ROOM_COLS 4
#define ROOM_ROWS 3
#define ROOM_COUNT (ROOM_COLS * ROOM_ROWS)
#define ROOM_EDGES (2 * ROOM_COUNT - ROOM_COLS - ROOM_ROWS)

const char *factory_name(uint32_t floor)
{
    if (floor <= 2) {
        return floor_names[floor == 2 ? 1 : 0];
    }
    return floor_names[2 + (floor - 3) % 4];
}

static uint8_t terrain(char c)
{
    const char *legend = ".#!+^>v<12";
    const char *found = strchr(legend, c);
    return found == NULL ? WALL : (uint8_t)(found - legend);
}

static uint32_t draw(uint32_t *state)
{
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

static int center(int room)
{
    return (5 * (room / ROOM_COLS) + 2) * FLOOR_W + 5 * (room % ROOM_COLS) + 2;
}

static void place_interior(uint8_t *board, int room, const char *stamp, int turns)
{
    for (int i = 0; i < 9; i++) {
        int x = i % 3 - 1;
        int y = i / 3 - 1;
        for (int n = 0; n < turns; n++) {
            int old_x = x;
            x = -y;
            y = old_x;
        }
        uint8_t tile = terrain(stamp[i]);
        if (tile >= NORTH_BELT && tile <= WEST_BELT) {
            tile = NORTH_BELT + (tile - NORTH_BELT + turns) % 4;
        }
        board[center(room) + y * FLOOR_W + x] = tile;
    }
}

static void connect_rooms(uint8_t *board, uint32_t *rng, int *exits)
{
    int group[ROOM_COUNT], edges[ROOM_EDGES], count = 0;
    for (int i = 0; i < ROOM_COUNT; i++) {
        group[i] = i;
        if (i % ROOM_COLS + 1 < ROOM_COLS) {
            edges[count++] = 2 * i;
        }
        if (i / ROOM_COLS + 1 < ROOM_ROWS) {
            edges[count++] = 2 * i + 1;
        }
    }
    /* Randomized Kruskal tree, with some redundant doors for alternate routes. */
    while (count > 0) {
        int index = (int)(draw(rng) % (uint32_t)count);
        int edge = edges[index], a = edge / 2;
        int direction = edge % 2 == 0 ? 1 : 2;
        int b = a + (direction == 1 ? 1 : ROOM_COLS);
        int stride = direction == 1 ? 1 : FLOOR_W;
        edges[index] = edges[--count];
        if (group[a] == group[b] && draw(rng) % 4u != 0) {
            continue;
        }
        int old = group[b];
        for (int i = 0; i < ROOM_COUNT; i++) {
            if (group[i] == old) {
                group[i] = group[a];
            }
        }
        exits[a] |= 1 << direction;
        exits[b] |= 1 << ((direction + 2) % 4);
        board[center(a) + 2 * stride] = DECK;
        board[center(b) - 2 * stride] = DECK;
    }
}

/* Select among the farthest eligible rooms, measured in connected doors. */
static int destination(const int *exits, int from, uint32_t *rng)
{
    static const int offsets[] = {-ROOM_COLS, 1, ROOM_COLS, -1};
    int distance[ROOM_COUNT] = {0}, queue[ROOM_COUNT];
    int count = 1;
    queue[0] = from;
    distance[from] = 1;
    for (int i = 0; i < count; i++) {
        int room = queue[i];
        for (int dir = 0; dir < 4; dir++) {
            int next = room + offsets[dir];
            if ((exits[room] & (1 << dir)) != 0 && distance[next] == 0) {
                distance[next] = distance[room] + 1;
                queue[count++] = next;
            }
        }
    }
    int best = 1, offset = (int)(draw(rng) % (ROOM_COUNT - 1));
    for (int i = 0; i < ROOM_COUNT - 1; i++) {
        int candidate = 1 + (offset + i) % (ROOM_COUNT - 1);
        if (i == 0 || distance[candidate] > distance[best]) {
            best = candidate;
        }
    }
    return best;
}

/* An eastbound shipping lane gives a one-action pilot its first delivery.
 * Room choices, side doors, lane length and delivery stops all use the run seed. */
static void dispatch_lane(uint8_t *board, uint32_t *rng)
{
    int last_room = 2 + (int)(draw(rng) % 2u);
    int relay_room = 1 + (int)(draw(rng) % (uint32_t)(last_room - 1));
    int relay = center(relay_room);
    int lift = center(last_room);
    for (int cell = center(0); cell <= lift; cell++) {
        board[cell] = DECK;
    }
    board[relay] = RELAY;
    board[relay + 1] = EAST_BELT;
    board[lift] = LIFT;
}

void factory_generate(uint8_t *board, uint32_t seed, uint32_t floor)
{
    const char **rooms = floor == 1   ? dispatch_rooms
                         : floor == 2 ? switchback_rooms
                                      : room_sets[(floor - 3) % 4];
    uint32_t rng = seed ^ (floor * 0x9e3779b9u);
    if (rng == 0) {
        rng = 0x85ebca6bu;
    }
    memset(board, WALL, FLOOR_CELLS);
    for (int room = 0; room < ROOM_COUNT; room++) {
        const char *stamp = rooms[draw(&rng) % 4u];
        place_interior(board, room, stamp, (int)(draw(&rng) % 4u));
    }
    int exits[ROOM_COUNT] = {0};
    connect_rooms(board, &rng, exits);
    if (floor == 1) {
        dispatch_lane(board, &rng);
        return;
    }
    int relay = destination(exits, 0, &rng);
    int lift = destination(exits, relay, &rng);
    board[center(relay)] = RELAY;
    board[center(lift)] = LIFT;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
