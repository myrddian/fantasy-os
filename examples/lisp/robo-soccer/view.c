/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ui.h"

#include <cons32_gfx.h>
#include <kernel.h>
#include <stddef.h>
#include <string.h>

static struct {
    uint8_t points[100];
    uint32_t preview_at, key_at;
    int32_t last_key;
    bool active, training, quit, paused, single, preview;
} ui;

static bool draw_text(int32_t x, int32_t y, const char *text, uint32_t length, uint32_t color)
{
    return gfx_text(x, y, (const uint8_t *)text, length, color,
                    CONS32_GFX_TRANSPARENT) == CONS32_DEVICE_OK;
}

bool soccer_view_text(int32_t x, int32_t y, const char *label, uint32_t color)
{
    return draw_text(x, y, label, (uint32_t)strlen(label), color);
}

bool soccer_view_fill(int32_t x, int32_t y, uint32_t w, uint32_t h, uint32_t color)
{
    return gfx_fill(x, y, w, h, color) == CONS32_DEVICE_OK;
}

static bool palette(void)
{
    static const uint32_t colors[] = {
        0x0C1421, 0x162436, 0x29415A, 0x101B29, 0xEBF4EF, 0x9FB4C5,
        0x5DDFB7, 0xFF9283, 0xF4C981
    };
    for (uint32_t i = 0; i < sizeof(colors) / sizeof(colors[0]); i++) {
        if (gfx_palette_set(INK + i, colors[i]) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    return true;
}

void soccer_view_digits(char *out, int32_t value)
{
    out[0] = (char)('0' + value / 10);
    out[1] = (char)('0' + value % 10);
}

bool soccer_view_title(const char *mode)
{
    return soccer_view_text(48, 18, "R O B O - S O C C E R", TYPE) && soccer_view_text(416, 18, mode, MINT) &&
           soccer_view_fill(48, 44, 544, 1, BORDER);
}

static bool training_footer(void)
{
    return soccer_view_fill(48, 452, 544, 24, INK) &&
           soccer_view_text(48, 456, ui.paused ?
               "PAUSED  SPACE RUN  N ONE GENERATION  D DUEL  M MUSIC  Q QUIT" :
               "SPACE PAUSE  N STEP GEN  D DUEL  M MUSIC  Q QUIT", MUTED);
}

static bool training_layout(void)
{
    return soccer_view_fill(0, 0, 640, 480, INK) && soccer_view_title("GENETIC TRAINING") &&
           soccer_view_text(48, 74, "Evaluating autonomous players", MUTED) &&
           soccer_view_fill(48, 102, 288, 201, PANEL) &&
           soccer_view_text(56, 94, "LIVE TRAINING MATCH", MINT) &&
           soccer_pitch_show() && training_footer();
}

bool soccer_view_present(void)
{
    return gfx_present(NULL) == CONS32_DEVICE_OK;
}

bool soccer_ui_restore(void)
{
    return soccer_pitch_setup() && training_layout() && soccer_view_present() && training_layout();
}

bool soccer_ui_open(void)
{
    if (ui.active || gfx_open(CONS32_GFX_BUFFERED_640, CONS32_GFX_HIDDEN) != CONS32_DEVICE_OK) {
        return false;
    }
    memset(&ui, 0, sizeof(ui));
    if (!palette() || !soccer_ui_restore() || gfx_reveal() != CONS32_DEVICE_OK) {
        gfx_close();
        return false;
    }
    ui.active = true;
    ui.training = true;
    soccer_music_open();
    return true;
}

void soccer_ui_close(void)
{
    if (ui.active) {
        soccer_music_close();
        gfx_close();
        ui.active = false;
    }
}

static bool training_key(uint32_t now)
{
    if (!KeyAvail()) {
        return true;
    }
    int32_t key = GetChar();
    if (key >= 'A' && key <= 'Z') {
        key += 'a' - 'A';
    }
    bool fresh = key != ui.last_key || now - ui.key_at >= 150u;
    ui.last_key = key;
    ui.key_at = now;
    bool changed = false;
    if (key == 'q' || key == 27 || key < 0) {
        ui.quit = true;
    } else if (fresh && key == 'm') {
        soccer_music_toggle();
    } else if (fresh && key == ' ') {
        ui.paused = !ui.paused;
        ui.single = false;
        changed = true;
    } else if (fresh && key == 'n') {
        ui.single = true;
        ui.paused = false;
        changed = true;
    } else if (fresh && key == 'd') {
        ui.preview = true;
        ui.paused = false;
        changed = true;
    }
    return !changed || (training_footer() && soccer_view_present() && training_footer());
}

bool soccer_ui_service(const SoccerMatch *match)
{
    if (!ui.active || !ui.training) {
        return true;
    }
    do {
        uint32_t now = TimeMs();
        if (!training_key(now) || ui.quit) {
            ui.quit = true;
            return false;
        }
        soccer_music_service();
        if (match != NULL && (int32_t)(now - ui.preview_at) >= 0) {
            ui.preview_at = now + 150u;
            if (!soccer_pitch_draw(match)) {
                ui.quit = true;
                return false;
            }
        }
        if (ui.paused && gfx_wait_frame(NULL) != CONS32_DEVICE_OK) {
            ui.quit = true;
            return false;
        }
    } while (ui.paused);
    return true;
}

bool soccer_ui_cancelled(void)
{
    return !soccer_ui_service(NULL);
}

bool soccer_ui_preview(void)
{
    bool requested = ui.active && ui.training && ui.preview && !ui.quit;
    ui.preview = false;
    return requested;
}

static bool progress_label(const char *label)
{
    return soccer_view_fill(48, 67, 544, 25, INK) &&
           soccer_view_text(48, 70, label, MUTED);
}

bool soccer_ui_progress(int32_t generation, int32_t done, int32_t size)
{
    char label[] = "GEN 00   PROGRAMS EVALUATED  00 / 00";
    soccer_view_digits(label + 4, generation);
    soccer_view_digits(label + 29, done);
    soccer_view_digits(label + 34, size);
    return ui.active && progress_label(label) && soccer_view_present() && progress_label(label);
}

static bool chart(int32_t generation)
{
    int32_t first = generation >= 17 ? generation - 17 : 0;
    if (!soccer_view_fill(348, 102, 244, 201, PANEL) ||
        !soccer_view_text(360, 114, "MATCH POINTS", MUTED) ||
        !soccer_view_fill(360, 274, 220, 1, BORDER)) {
        return false;
    }
    for (int32_t i = first; i <= generation; i++) {
        uint32_t bar = 7u * ui.points[i] + 1u;
        if (!soccer_view_fill(360 + 12 * (i - first), 274 - (int32_t)bar, 9, bar,
                              i == generation ? MINT : BORDER)) {
            return false;
        }
    }
    char range[] = "G00                     G00";
    soccer_view_digits(range + 1, first);
    soccer_view_digits(range + sizeof(range) - 3, generation);
    return soccer_view_text(360, 279, range, MUTED);
}

bool soccer_view_program(int32_t x, int32_t y, uint32_t width, const char *title,
                         const char *program, int32_t rows, uint32_t color)
{
    if (!soccer_view_fill(x, y, width, (uint32_t)(40 + 17 * rows), PANEL) ||
        !soccer_view_text(x + 16, y + 11, title, color)) {
        return false;
    }
    uint32_t columns = (width - 32u) / 8u;
    for (int32_t row = 0; row < rows && *program != 0; row++) {
        uint32_t width = 0, space = 0;
        while (width < columns && program[width] != 0) {
            if (program[width] == ' ') {
                space = width;
            }
            width++;
        }
        if (width == columns && program[width] != 0 && space != 0 && row < rows - 1) {
            width = space;
        }
        bool clipped = row == rows - 1 && program[width] != 0;
        if (!draw_text(x + 16, y + 33 + 17 * row, program, clipped ? columns - 3 : width, TYPE) ||
            (clipped && !soccer_view_text(x + 16 + (int32_t)(8 * (columns - 3)),
                                          y + 33 + 17 * row, "...", MUTED))) {
            return false;
        }
        program += width;
        if (*program == ' ') {
            program++;
        }
    }
    return true;
}

static bool generation_panel(int32_t generation, const char *stats, const char *program)
{
    return soccer_view_fill(48, 50, 544, 18, INK) && soccer_view_text(48, 51, stats, TYPE) &&
           training_footer() && chart(generation) &&
           soccer_view_program(48, 308, 544, "BEST LISP PROGRAM", program, 5, MINT);
}

bool soccer_ui_generation(int32_t generation, int32_t points, int32_t difference,
                          int32_t nodes, const char *program)
{
    if (!ui.active || !ui.training) {
        return false;
    }
    ui.points[generation] = (uint8_t)points;
    if (ui.single) {
        ui.single = false;
        ui.paused = true;
    }
    soccer_music_event(SOCCER_HALF);
    char stats[] = "GEN 00       POINTS 00 / 18       GOALS +00       NODES 00";
    soccer_view_digits(stats + 4, generation);
    soccer_view_digits(stats + 20, points);
    stats[40] = difference < 0 ? '-' : '+';
    soccer_view_digits(stats + 41, soccer_abs(difference));
    soccer_view_digits(stats + sizeof(stats) - 3, nodes);
    return generation_panel(generation, stats, program) && soccer_view_present() &&
           generation_panel(generation, stats, program);
}

bool soccer_ui_replay(const SoccerSelection *selection)
{
    bool close = !ui.active;
    if (close && !soccer_ui_open()) {
        return false;
    }
    ui.training = false;
    bool ok = soccer_replay(selection);
    if (close) {
        soccer_ui_close();
    } else {
        ui.training = true;
        ui.paused = true;
        ok = soccer_ui_restore() && ok;
    }
    return ok;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
