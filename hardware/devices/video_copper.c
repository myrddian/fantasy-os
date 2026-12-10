/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "graphics_layout.h"
#include "video_copper.h"

#include "video_internal.h"

#include <string.h>

#define COPPER_MOVE UINT32_C(0x80000000)
#define COPPER_RESERVED UINT32_C(0x7ff00000)
#define COPPER_FIELD UINT32_C(0x3ff)
#define COPPER_BAD_LIST UINT32_C(0x100)
#define COPPER_MAX_MOVES_PER_ROW UINT32_C(8)

static const enum video_word scene_words[COPPER_SCENE_TARGETS] = {
    [COPPER_BACKDROP] = VIDEO_BACKDROP,     [COPPER_BG0_SCROLL] = VIDEO_BG0_SCROLL,
    [COPPER_BG1_SCROLL] = VIDEO_BG1_SCROLL, [COPPER_BG1_PA] = VIDEO_BG1_PA,
    [COPPER_BG1_PB] = VIDEO_BG1_PB,         [COPPER_BG1_PC] = VIDEO_BG1_PC,
    [COPPER_BG1_PD] = VIDEO_BG1_PD,         [COPPER_BG1_REF_X] = VIDEO_BG1_REF_X,
    [COPPER_BG1_REF_Y] = VIDEO_BG1_REF_Y,
};

static const uint8_t *copper_bank(const uint8_t *state, bool display, uint32_t select)
{
    uint32_t bank = (display ? 2u : 0u) + ((select >> 1) & 1);
    return state + graphics_layout(state)->copper_bank + bank * CONS32_COPPER_BANK_BYTES;
}

static uint32_t move_target(uint32_t code)
{
    return (code >> 10) & COPPER_FIELD;
}

static bool move_value_valid(bool display, uint32_t target, uint32_t value)
{
    if (!display) {
        return target < COPPER_SCENE_TARGETS && video_word_valid(scene_words[target], value);
    }
    if (target <= VIDEO_DISPLAY_KEY - VIDEO_DISPLAY_CONTROL) {
        return video_word_valid((enum video_word)(VIDEO_DISPLAY_CONTROL + target), value);
    }
    if (target - VIDEO_COPPER_GLYPH < VIDEO_COPPER_GLYPH_TARGETS) {
        uint32_t index = VIDEO_DISPLAY_GLYPH_CONTROL + target - VIDEO_COPPER_GLYPH;
        return video_word_valid((enum video_word)index, value);
    }
    if (target - VIDEO_COPPER_REGION < VIDEO_COPPER_REGION_TARGETS) {
        return true; /* Every region word is a valid value, as for the registers. */
    }
    return target >= VIDEO_COPPER_RASTER_PALETTE && target < VIDEO_COPPER_SCENE_PALETTE + 256 &&
           value <= UINT32_C(0xffffff);
}

VideoCopperScan video_copper_scan(const uint8_t *state, bool display, uint32_t select)
{
    if (!(select & 1)) {
        return (VideoCopperScan){0};
    }

    const uint8_t *bank = copper_bank(state, display, select);
    uint32_t height = display ? CONS32_HIRES_HEIGHT : CONS32_SCREEN_HEIGHT;
    uint32_t last_line = 0;
    uint32_t row_moves = 0;
    for (uint32_t index = 0; index < VIDEO_COPPER_ENTRIES; index++) {
        uint32_t code = le_read(bank + 8 * index);
        uint32_t value = le_read(bank + 8 * index + 4);
        uint32_t line = code & COPPER_FIELD;
        if (code == 0 && value == 0) {
            return (VideoCopperScan){.checked = index + 1, .valid = true};
        }
        if (line > last_line) {
            row_moves = 0;
        }
        row_moves++;
        if ((code & (COPPER_MOVE | COPPER_RESERVED)) != COPPER_MOVE || line >= height ||
            line < last_line || row_moves > COPPER_MAX_MOVES_PER_ROW ||
            !move_value_valid(display, move_target(code), value)) {
            return (VideoCopperScan){.checked = index + 1};
        }
        last_line = line;
    }
    return (VideoCopperScan){.checked = VIDEO_COPPER_ENTRIES};
}

static VideoCopperScan latch(uint8_t *state, bool display, uint32_t select,
                             enum video_extension_word effective, enum video_extension_word error)
{
    VideoCopperScan scan = video_copper_scan(state, display, select);
    uint32_t fault = 0;
    if (!scan.valid && scan.checked != 0) {
        fault = COPPER_BAD_LIST | ((scan.checked - 1) << 16);
    }
    video_extension_write(state, effective, scan.valid ? select : 0);
    video_extension_write(state, error, fault);
    return scan;
}

uint32_t video_copper_latch_scene(uint8_t *state)
{
    uint32_t select = video_extension_read(state, VIDEO_SCENE_COPPER_SELECT);
    VideoCopperScan scan =
        latch(state, false, select, VIDEO_SCENE_COPPER_EFFECTIVE, VIDEO_SCENE_COPPER_ERROR);
    return scan.checked + (scan.valid ? scan.checked - 1 : 0);
}

void video_copper_latch_display(uint8_t *state)
{
    uint32_t select = video_extension_read(state, VIDEO_DISPLAY_COPPER_SELECT);
    VideoCopperScan scan =
        latch(state, true, select, VIDEO_DISPLAY_COPPER_EFFECTIVE, VIDEO_DISPLAY_COPPER_ERROR);
    if (scan.valid) {
        memcpy(state + graphics_layout(state)->copper_palette, state + CONS32_PALETTE_OFFSET,
               VIDEO_PALETTE_BYTES);
    }
}

VideoCopperCursor video_copper_begin(const uint8_t *state, bool display)
{
    enum video_extension_word word =
        display ? VIDEO_DISPLAY_COPPER_EFFECTIVE : VIDEO_SCENE_COPPER_EFFECTIVE;
    uint32_t select = video_extension_read(state, word);
    return (VideoCopperCursor){.bank = (select & 1) ? copper_bank(state, display, select) : NULL};
}

bool video_copper_next(VideoCopperCursor *cursor, uint32_t line, uint32_t *target, uint32_t *value)
{
    /* Effective banks have been validated and remain locked while used. */
    if (cursor->bank == NULL || cursor->next == VIDEO_COPPER_ENTRIES) {
        return false;
    }
    const uint8_t *entry = cursor->bank + 8 * cursor->next;
    uint32_t code = le_read(entry);
    if (code == 0 || (code & COPPER_FIELD) > line) {
        return false;
    }
    *target = move_target(code);
    *value = le_read(entry + 4);
    cursor->next++;
    return true;
}

VideoSceneRow video_copper_scene_base(const uint8_t *state)
{
    VideoSceneRow row;
    for (uint32_t target = 0; target < COPPER_SCENE_TARGETS; target++) {
        row.values[target] = video_read(state, scene_words[target]);
    }
    return row;
}

void video_copper_scene_rows(const uint8_t *state, VideoSceneRow *rows, uint32_t height)
{
    VideoSceneRow row = video_copper_scene_base(state);
    VideoCopperCursor cursor = video_copper_begin(state, false);
    for (uint32_t y = 0; y < height; y++) {
        uint32_t target, value;
        while (video_copper_next(&cursor, y, &target, &value)) {
            row.values[target] = value;
        }
        rows[y] = row;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
