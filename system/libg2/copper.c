/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* The Display Copper (spec/abi/libg2-v1.md#palette-and-display). A list is `count` moves, each
 * CONS32_COPPER_MOVE(line, target) and its value, checked as LIBGFX v1's gfx_copper_move checks
 * a display move. The library writes it and its END to the bank that is not live, selects that
 * bank and waits for the latch, which a running frame delays to its publication (peripherals
 * v14 ruling R5). A call that would wait returns BUSY with interrupts off and writes nothing. */

#define COPPER_MOVES 1023u /* a bank's 1,024 entries less the END */
#define COPPER_LINES 768u
#define COPPER_PER_LINE 8u
#define COPPER_MOVE_BIT 0x80000000u
#define COPPER_RESERVED 0x7FF00000u
#define COPPER_LIVE 0x103u /* the effective selection and the bad-list flag */
#define COPPER_SELECTED 3u /* the effective selection */

static bool target_valid(uint32_t target, uint32_t value)
{
    if (target <= CONS32_COPPER_PRESENT_KEY) {
        return (target != CONS32_COPPER_PRESENT_CONTROL || value <= 3u) &&
               (target != CONS32_COPPER_PRESENT_KEY || value <= 255u);
    }
    if (target == CONS32_COPPER_GLYPH_CONTROL) {
        return value <= 5u;
    }
    if (target == CONS32_COPPER_GLYPH_FONT) {
        return value <= 0xFFFu;
    }
    if (target == CONS32_COPPER_GLYPH_ORIGIN ||
        (target >= CONS32_COPPER_REGION(0, 0) && target <= CONS32_COPPER_REGION(15, 3))) {
        return true;
    }
    return target >= CONS32_COPPER_RASTER_RGB(0) && target <= CONS32_COPPER_SCENE_RGB(255) &&
           value <= 0xFFFFFFu;
}

static bool list_valid(const uint32_t *moves, uint32_t count)
{
    uint32_t last = 0;
    uint32_t on_line = 0;

    if (count > COPPER_MOVES || (count != 0 && !g2_word_buffer(moves, count * 8u))) {
        return false;
    }
    for (uint32_t i = 0; i < count; i++) {
        uint32_t word = moves[2u * i];
        uint32_t line = word & 0x3FFu;
        if ((word & COPPER_MOVE_BIT) == 0 || (word & COPPER_RESERVED) != 0 ||
            line >= COPPER_LINES || line < last || !target_valid((word >> 10) & 0x3FFu, moves[2u * i + 1u])) {
            return false;
        }
        on_line = line == last && i != 0 ? on_line + 1u : 1u;
        if (on_line > COPPER_PER_LINE) {
            return false;
        }
        last = line;
    }
    return true;
}

/* The bank to write: the one the selection does not name, or with no selection the one the
 * live list is not in. A bank still live because the last selection has not latched is waited
 * for. */
static Cons32DeviceStatus writable_bank(uint32_t *bank)
{
    for (uint32_t blanks = 0; blanks <= G2_SETTLE_FRAMES; blanks++) {
        Cons32DeviceStatus status;
        uint32_t enabled = g2_guard_begin(&status);
        uint32_t requested = *CONS32_DISPLAY_COPPER;
        uint32_t live = *CONS32_DISPLAY_COPPER_STATUS & 3u;
        g2_guard_end(enabled);
        if (status != CONS32_DEVICE_OK) {
            return status;
        }
        uint32_t named = (requested & CONS32_COPPER_ENABLE) ? requested : live;
        *bank = (named & CONS32_COPPER_ENABLE) ? ((named >> 1) & 1u) ^ 1u : 0u;
        if (live != (CONS32_COPPER_ENABLE | (*bank << 1))) {
            return CONS32_DEVICE_OK;
        }
        gfx_wait(CONS32_GFX_WAIT_FRAME);
    }
    return CONS32_DEVICE_CONFLICT;
}

/* Selects `selection` and waits, at most G2_SETTLE_FRAMES blanks, until it is live. The status
 * is read in a guarded span, so a lent session never takes a borrower's selection for its own.
 * A list is live with the bad-list flag clear (the library's lists pass the device's checks);
 * no list is live once the effective selection is 0, whatever the flag of an older list. */
static Cons32DeviceStatus select_and_wait(uint32_t selection)
{
    uint32_t mask = selection != 0 ? COPPER_LIVE : COPPER_SELECTED;
    Cons32DeviceStatus status;
    uint32_t enabled = g2_guard_begin(&status);

    if (status == CONS32_DEVICE_OK) {
        *CONS32_DISPLAY_COPPER = selection;
    }
    g2_guard_end(enabled);
    for (uint32_t blanks = 0; status == CONS32_DEVICE_OK; blanks++) {
        enabled = g2_guard_begin(&status);
        bool live = (*CONS32_DISPLAY_COPPER_STATUS & mask) == selection;
        g2_guard_end(enabled);
        if (status != CONS32_DEVICE_OK || live) {
            return status;
        }
        if (blanks == G2_SETTLE_FRAMES) {
            return CONS32_DEVICE_CONFLICT;
        }
        gfx_wait(CONS32_GFX_WAIT_FRAME);
    }
    return status;
}

static Cons32DeviceStatus may_wait(void)
{
    Cons32DeviceStatus status = g2_access();

    if (status == CONS32_DEVICE_OK && __builtin_rdctx(7) == 0) {
        status = CONS32_DEVICE_BUSY;
    }
    return status;
}

Cons32DeviceStatus g2_copper_commit(const uint32_t *moves, uint32_t count)
{
    static const uint32_t end[2] = {0, 0};
    uint32_t bank = 0;

    Cons32DeviceStatus status = g2_access();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!list_valid(moves, count)) {
        return CONS32_DEVICE_INVALID;
    }
    status = may_wait();
    if (status == CONS32_DEVICE_OK) {
        status = writable_bank(&bank);
    }
    if (status == CONS32_DEVICE_OK) {
        status = g2_copy_words(CONS32_DISPLAY_COPPER_BANK(bank), moves, 2u * count);
    }
    if (status == CONS32_DEVICE_OK) {
        status = g2_copy_words(CONS32_DISPLAY_COPPER_BANK(bank) + 2u * count, end, 2u);
    }
    if (status == CONS32_DEVICE_OK) {
        status = select_and_wait(CONS32_COPPER_ENABLE | (bank << 1));
    }
    return status;
}

Cons32DeviceStatus g2_copper_disable(void)
{
    Cons32DeviceStatus status = may_wait();

    return status == CONS32_DEVICE_OK ? select_and_wait(0) : status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
