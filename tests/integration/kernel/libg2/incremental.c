/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "passes.h"

/* Incremental writes (spec/abi/libg2-v1.md#incremental-writes): incremental, history_free and
 * shadow_invalidated. The working set is read through the bus: the 13 surface slots, the first
 * SNAP_SLOTS transfer slots in the part's order and the list words before them. A word the
 * submit wrote differs from what the bank held, so bank_words is the number of words that
 * changed. */

#define SURFACE_WORDS (13u * 16u)
#define SNAP_SLOTS 104u
#define TRANSFER_WORDS (SNAP_SLOTS * 16u)
#define LIST_WORDS (SNAP_SLOTS + 2u)
#define SNAP_WORDS (SURFACE_WORDS + TRANSFER_WORDS + LIST_WORDS)
#define HISTORY 40u
#define EDITS 200u
#define HISTORY_ASSETS 6u

typedef struct {
    uint32_t count; /* the words that differ */
    uint32_t surface, transfer, list; /* the first that differs in each range, or ~0 */
} Diff;

static uint32_t before[SNAP_WORDS], after[SNAP_WORDS];
static uint32_t assets[14];
static uint32_t seed = 12345u;
static uint32_t last_fence;

static uint32_t transfer_slot(uint32_t n)
{
    return n < 63u ? 192u + n : 32u + (n - 63u);
}

static void snapshot(uint32_t *words)
{
    uint32_t at = 0;

    for (uint32_t i = 0; i < SURFACE_WORDS; i++) {
        words[at++] = SLOT(3u + i / 16u)[i % 16u];
    }
    for (uint32_t i = 0; i < TRANSFER_WORDS; i++) {
        words[at++] = SLOT(transfer_slot(i / 16u))[i % 16u];
    }
    for (uint32_t i = 0; i < LIST_WORDS; i++) {
        words[at++] = LIST[i];
    }
}

/* Surfaces and transfers are counted by slot, list words by index. */
static Diff diff(void)
{
    Diff d = {0, ~0u, ~0u, ~0u};

    for (uint32_t i = SNAP_WORDS; i-- > 0;) {
        if (before[i] == after[i]) {
            continue;
        }
        d.count++;
        if (i < SURFACE_WORDS) {
            d.surface = i / 16u;
        } else if (i < SURFACE_WORDS + TRANSFER_WORDS) {
            d.transfer = (i - SURFACE_WORDS) / 16u;
        } else {
            d.list = i - SURFACE_WORDS - TRANSFER_WORDS;
        }
    }
    return d;
}

/* A submit of the list between two snapshots. Without REBUILD bank_words is the words that
 * changed. */
static int32_t submitted(uint32_t flags, Diff *d)
{
    snapshot(before);
    OK(g2_submit(&list, flags | CONS32_G2_FLIP, &last_fence));
    snapshot(after);
    *d = diff();
    CHECK((flags & CONS32_G2_REBUILD) != 0 || bank_words() == d->count);
    return 0;
}

static int32_t assets_free(uint32_t count)
{
    OK(g2_frame_wait(last_fence, CONS32_G2_PUBLISHED, FOREVER));
    for (uint32_t i = 0; i < count; i++) {
        OK(g2_asset_free(assets[i]));
    }
    return 0;
}

/* `count` copies from assets[0 .. count - 1], then fills to 100 commands. */
static int32_t copies_then_fills(uint32_t count)
{
    for (uint32_t i = 0; i < 14u; i++) {
        OK(g2_asset_alloc(64u, 0, &assets[i]));
        OK(g2_asset_surface(assets[i], 8u, 8u, 8u, CONS32_G2_8BPP));
    }
    fills(100u, 8);
    for (uint32_t i = 0; i < count; i++) {
        pool[i].op = CONS32_G2_OP_COPY;
        pool[i].source = assets[i];
    }
    return 0;
}

/* incremental: an unchanged list writes nothing; a moved fill writes its changed word; a fill
 * moved outside the clip and a copy switched to a fourteenth asset write the words after them
 * and no others; a surface withdrawn and named again is written again; a REBUILD writes every
 * word. */
int32_t incremental(void)
{
    Diff d;

    CHECK(copies_then_fills(13u) == 0);
    CHECK(submitted(CONS32_G2_REBUILD, &d) == 0);
    CHECK(submitted(0, &d) == 0 && d.count == 0);
    pool[50].x = (int16_t)(pool[50].x + 1);
    CHECK(submitted(0, &d) == 0 && d.count == 1u && d.transfer == 50u);
    pool[60].x = 2000;
    CHECK(submitted(0, &d) == 0 && d.count != 0 && d.surface == ~0u);
    CHECK(d.transfer == 60u && d.list >= 61u);
    pool[60].x = 0;
    CHECK(submitted(0, &d) == 0 && d.transfer == 60u);
    pool[5].source = assets[13];
    CHECK(submitted(0, &d) == 0 && d.count != 0 && d.surface == 5u && d.transfer == ~0u);
    pool[12].mode = CONS32_G2_HIDE; /* the last surface is withdrawn, then named again */
    CHECK(submitted(0, &d) == 0 && SLOT(15)[3] == 0 && d.surface == 12u);
    pool[12].mode = 0;
    CHECK(submitted(0, &d) == 0 && SLOT(15)[3] != 0 && d.surface == 12u);
    CHECK(submitted(CONS32_G2_REBUILD, &d) == 0);
    CHECK(bank_words() == 100u * 16u + 101u + 13u * 16u);
    return assets_free(14u);
}

static uint32_t random_below(uint32_t limit)
{
    seed = seed * 1103515245u + 12345u;
    return (seed >> 8) % limit;
}

/* The history pool: fills, copies and keys from HISTORY_ASSETS assets, lines and clips. */
static void history_pool(void)
{
    fills(HISTORY, 24);
    for (uint32_t i = 0; i < HISTORY; i++) {
        uint32_t kind = i % 8u;
        if (kind == 1u || kind == 5u) {
            pool[i].op = kind == 1u ? CONS32_G2_OP_COPY : CONS32_G2_OP_KEY;
            pool[i].source = assets[(i / 4u) % HISTORY_ASSETS];
            pool[i].color &= 255u;
        } else if (kind == 3u) {
            pool[i].op = CONS32_G2_OP_LINE;
        } else if (kind == 7u) {
            pool[i].op = CONS32_G2_OP_CLIP;
            pool[i].w = 600;
            pool[i].h = 500;
        }
    }
}

/* One random edit: a move, a relink (two nodes swapped in the chain), a removal or a return,
 * a colour or a copy's source, a logic mode, or the hidden bit. */
static void edit(Cons32G2Cmd **order, bool *in)
{
    uint32_t a = random_below(HISTORY), b = random_below(HISTORY);
    Cons32G2Cmd *cmd = order[a];

    switch (random_below(6u)) {
    case 0:
        cmd->x = (int16_t)(cmd->x + (int32_t)random_below(41u) - 20);
        cmd->y = (int16_t)(cmd->y + (int32_t)random_below(41u) - 20);
        break;
    case 1:
        order[a] = order[b];
        order[b] = cmd;
        break;
    case 2:
        in[a] = !in[a];
        break;
    case 3:
        if (cmd->op == CONS32_G2_OP_COPY || cmd->op == CONS32_G2_OP_KEY) {
            cmd->source = assets[random_below(HISTORY_ASSETS)];
        }
        cmd->color = random_below(256u);
        break;
    case 4:
        cmd->mode = (uint8_t)((cmd->mode & CONS32_G2_HIDE) | random_below(4u));
        break;
    default:
        cmd->mode ^= CONS32_G2_HIDE;
        break;
    }
    Cons32G2Cmd **link_to = &list.first;
    for (uint32_t i = 0; i < HISTORY; i++) {
        if (in[i]) {
            *link_to = order[i];
            link_to = &order[i]->next;
        }
    }
    *link_to = NULL;
}

/* A checksum of what the last submit's part holds: the surface slots (only word 3 of one
 * withdrawn), its transfer slots and its list words with JUMP 512. Words the part does not use
 * are left out: they hold whatever earlier tests left. */
static uint32_t part_sum(void)
{
    Cons32G2Frame frame;
    uint32_t sum = 2166136261u;

    if (g2_frame_status(&frame) != CONS32_DEVICE_OK) {
        return 0;
    }
    for (uint32_t s = 0; s < 13u; s++) {
        bool live = SLOT(3u + s)[3] != 0;
        for (uint32_t i = live ? 0 : 3u; i < (live ? 16u : 4u); i++) {
            sum = (sum ^ SLOT(3u + s)[i]) * 16777619u;
        }
    }
    for (uint32_t n = 0; n < frame.transfers; n++) {
        for (uint32_t i = 0; i < 16u; i++) {
            sum = (sum ^ SLOT(transfer_slot(n))[i]) * 16777619u;
        }
    }
    for (uint32_t i = 1u; i <= frame.transfers + 1u; i++) {
        sum = (sum ^ LIST[i]) * 16777619u;
    }
    return sum;
}

/* Surface slots whose word 3 went from a surface to zero and back since `live` was last read:
 * a withdrawal and a later name in the same slot. */
static uint32_t renamed(uint8_t *state)
{
    uint32_t count = 0;

    for (uint32_t s = 0; s < 13u; s++) {
        bool live = SLOT(3u + s)[3] != 0;
        if (!live && state[s] == 1u) {
            state[s] = 2u;
        } else if (live) {
            count += state[s] == 2u ? 1u : 0u;
            state[s] = 1u;
        }
    }
    return count;
}

/* One run of EDITS edits from a fixed seed, a submit after each with `flags`, recording the
 * checksum of each submit's part in `sums` and the withdraw-then-rename events in `*renames`. */
static int32_t history_run(uint32_t flags, uint32_t *sums, uint32_t *renames)
{
    static Cons32G2Cmd *order[HISTORY];
    static bool in[HISTORY];
    uint8_t state[13] = {0};

    seed = 12345u;
    history_pool();
    for (uint32_t i = 0; i < HISTORY; i++) {
        order[i] = &pool[i];
        in[i] = true;
    }
    *renames = 0;
    for (uint32_t e = 0; e < EDITS; e++) {
        edit(order, in);
        Cons32DeviceStatus status = g2_submit(&list, flags | CONS32_G2_FLIP, &last_fence);
        if (status != CONS32_DEVICE_OK) {
            /* a part the device refused shows here, as a discarded commit */
            Print("history_free: flags %u, edit %u: submit %d\n", flags, e, status);
            return __LINE__;
        }
        sums[e] = part_sum();
        *renames += renamed(state);
    }
    return 0;
}

/* history_free: run A applies EDITS random edits with an incremental submit after each, so the
 * shadow carries the whole history; run B replays the same edits with REBUILD on every submit.
 * After each submit the two parts are the same, and run A withdrew a surface and named it again
 * at least once. */
int32_t history_free(void)
{
    static uint32_t incremental_sums[EDITS], rebuilt_sums[EDITS];
    uint32_t renames, rebuilt_renames;

    for (uint32_t i = 0; i < HISTORY_ASSETS; i++) {
        OK(g2_asset_alloc(256u, 0, &assets[i]));
        OK(g2_asset_surface(assets[i], 16u, 16u, 16u, CONS32_G2_8BPP));
    }
    CHECK(history_run(0, incremental_sums, &renames) == 0);
    CHECK(history_run(CONS32_G2_REBUILD, rebuilt_sums, &rebuilt_renames) == 0);
    for (uint32_t e = 0; e < EDITS; e++) {
        if (incremental_sums[e] != rebuilt_sums[e]) {
            Print("history_free: the part after edit %u differs\n", e);
            return __LINE__;
        }
    }
    if (renames == 0) {
        Print("history_free: no surface was withdrawn and named again\n");
        return __LINE__;
    }
    return assets_free(HISTORY_ASSETS);
}

/* A submit of `count` fills that writes every word. */
static int32_t whole(uint32_t count)
{
    OK(g2_submit(&list, CONS32_G2_FLIP, &last_fence));
    CHECK(bank_words() == count * 16u + count + 1u);
    return 0;
}

/* shadow_invalidated: after g2_raw_end, after a 2-pass submit and after a guarded span that
 * fails in the middle of the part's writes, the next submit writes every word. The first submit
 * withdraws the surfaces history_free left, so no withdrawal is counted after. */
int32_t shadow_invalidated(void)
{
    uint32_t fence;
    Diff d;

    fills(30u, 8);
    OK(g2_submit(&list, CONS32_G2_FLIP, &fence));
    CHECK(submitted(0, &d) == 0 && d.count == 0);
    OK(g2_raw_begin());
    OK(g2_raw_end());
    CHECK(whole(30u) == 0);
    fills(230u, 2);
    OK(g2_submit(&list, CONS32_G2_FLIP, &fence));
    fills(30u, 8);
    CHECK(whole(30u) == 0);
    for (uint32_t i = 0; i < 30u; i++) {
        pool[i].y = (int16_t)(pool[i].y + 1);
    }
    uint32_t sequence = *COMMIT_SEQ;
    g2_probe_fail_from(10u);
    Cons32DeviceStatus failed = g2_submit(&list, CONS32_G2_FLIP, &fence);
    g2_probe_fail_from(0);
    CHECK(failed == CONS32_DEVICE_CONFLICT && *COMMIT_SEQ == sequence);
    return whole(30u);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
