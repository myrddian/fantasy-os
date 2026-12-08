/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "button.h"
#include <cons32.h>
#include <cons32_gfx.h>
#include <kernel.h>
#include <string.h>

enum { FONT = 256, LEFT_CAP = 127, RIGHT_CAP, GLYPHS, MAX_WIDTH = 32 };
enum Ink { INK = 32, PAPER, RULE, TEXT, MUTED, MINT, AMBER, CORAL, DEEP };

static const RmButton *pressed;
static enum ButtonState resting;
static uint32_t pressed_at;

bool rm_button_font(void)
{
    static const uint8_t arrows[][8] = {
        {0x18, 0x3c, 0x7e, 0xdb, 0x18, 0x18, 0x18, 0x18},
        {0x18, 0x18, 0x18, 0x18, 0xdb, 0x7e, 0x3c, 0x18},
        {0x10, 0x18, 0x0c, 0xfe, 0xfe, 0x0c, 0x18, 0x10},
        {0x08, 0x18, 0x30, 0x7f, 0x7f, 0x30, 0x18, 0x08},
    };
    static uint8_t font[GLYPHS][16];
    for (int ch = 1; ch < GLYPHS; ch++) {
        uint8_t *bits = font[ch];
        if (ch == LEFT_CAP || ch == RIGHT_CAP) {
            uint8_t side = ch == LEFT_CAP ? 0x20 : 0x04;
            memset(bits + 2, side, 12);
            bits[1] = bits[14] = ch == LEFT_CAP ? 0x1f : 0xf8;
        } else {
            if (ch >= ' ') {
                for (int y = 2; y < 14; y++) {
                    bits[y] = CONS32_GLYPH_RAM[ch * 16 + y];
                }
            } else if (ch <= 4) {
                memcpy(bits + 4, arrows[ch - 1], 8);
            }
            bits[1] = bits[14] = 0xff;
        }
    }
    return gfx_glyph_load(FONT, font[0], sizeof(font)) == CONS32_DEVICE_OK;
}

bool rm_button_draw(const RmButton *b, enum ButtonState state)
{
    static const int ink[] = {MUTED, INK, RULE}, paper[] = {DEEP, MINT, PAPER};
    uint32_t cells[MAX_WIDTH];
    int len = (int)strlen(b->label);
    if (b->width > MAX_WIDTH || b->width < len + 2) {
        return false;
    }
    if (b == pressed) {
        resting = state;
        state = BUTTON_SELECTED;
    }
    int pad = (b->width - len) / 2;
    for (int i = 0; i < b->width; i++) {
        int glyph = ' ';
        if (i == 0 || i == b->width - 1) {
            glyph = i == 0 ? LEFT_CAP : RIGHT_CAP;
        } else if (i >= pad && i < pad + len) {
            glyph = (uint8_t)b->label[i - pad];
        }
        cells[i] = gfx_glyph_cell(FONT + glyph, ink[state], paper[state], false);
    }
    return gfx_glyph_cells(b->x, b->row, cells, b->width) == CONS32_DEVICE_OK;
}

void rm_button_release(void)
{
    if (pressed) {
        const RmButton *b = pressed;
        pressed = NULL;
        rm_button_draw(b, resting);
    }
}

/* Momentary controls have static descriptors. A redraw during the flash can
 * change their resting state, e.g. when an arrow reaches the last example. */
void rm_button_press(const RmButton *b)
{
    rm_button_release();
    pressed = b;
    pressed_at = TimeMs();
    rm_button_draw(b, BUTTON_READY);
}

void rm_button_tick(void)
{
    if (pressed && TimeMs() - pressed_at >= 160u) {
        rm_button_release();
    }
}

bool rm_button_hit(const RmButton *b, int col, int row)
{
    return row == b->row && col >= b->x && col < b->x + b->width;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
