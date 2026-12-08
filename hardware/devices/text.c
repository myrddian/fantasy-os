/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include "font8x16.h"

_Static_assert(sizeof cons32_boot_font == CONS32_FONT_BYTES, "Boot font fills font RAM");

const uint8_t *text_boot_font(void)
{
    return cons32_boot_font;
}

void text_reset(uint8_t *state)
{
    /* The text plane starts as blank light gray on black. The boot font fills font RAM. */
    uint8_t *text = state + CONS32_TEXT_OFFSET;
    for (uint32_t cell = 0; cell < CONS32_TEXT_COLUMNS * CONS32_TEXT_ROWS; cell++) {
        text[2 * cell] = 0x20;
        text[2 * cell + 1] = 0x07;
    }
    uint8_t *font = state + CONS32_FONT_OFFSET;
    for (uint32_t i = 0; i < CONS32_FONT_BYTES; i++) {
        font[i] = cons32_boot_font[i];
    }
    reg_write(state, CURSOR_STYLE, CURSOR_STYLE_RESET);
}

/* MODE, CURSOR and CURSOR_STYLE sit at offsets 0, 4 and 8 and need a full-word access. */
uint64_t text_register_access(uint8_t *state, uint32_t offset, bool write, uint32_t data)
{
    static const uint32_t index[3] = {MODE, CURSOR, CURSOR_STYLE};
    if (offset > 8) {
        return BUS_FAILURE;
    }
    uint32_t slot = index[offset / 4];
    if (!write) {
        return CONS32_BUS_READY | reg_read(state, slot);
    }
    if (slot == MODE) {
        if (data >= TEXT_MODES) {
            return BUS_REFUSAL(VALUE);
        }
        reg_write(state, slot, data);
    } else {
        reg_write(state, slot, slot == CURSOR_STYLE ? (data & 0xff03) : (data & 0xffff));
    }
    return CONS32_BUS_READY;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
