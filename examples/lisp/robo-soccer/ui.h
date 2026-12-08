/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef DEMO_ROBO_SOCCER_UI_H
#define DEMO_ROBO_SOCCER_UI_H

#include "soccer.h"

enum SoccerViewColor {
    INK = 32, PANEL, BORDER, SOCCER_VIEW_PITCH_KEY, TYPE, MUTED, MINT, CORAL, GOLD
};

#define SOCCER_GENERATIONS 100
#define SOCCER_PROGRAM_TEXT 512

typedef struct SoccerProgram {
    SoccerPolicy policy;
    char text[SOCCER_PROGRAM_TEXT];
} SoccerProgram;

typedef struct SoccerSelection {
    const SoccerProgram *programs;
    int32_t count, seed, style, left, right;
    bool duel;
} SoccerSelection;

bool soccer_ui_open(void);
void soccer_ui_close(void);
bool soccer_ui_service(const SoccerMatch *match);
bool soccer_ui_cancelled(void);
bool soccer_ui_preview(void);
bool soccer_ui_restore(void);
bool soccer_ui_progress(int32_t generation, int32_t done, int32_t size);
bool soccer_ui_generation(int32_t generation, int32_t points, int32_t difference,
                          int32_t nodes, const char *program);
bool soccer_ui_replay(const SoccerSelection *selection);
void soccer_music_service(void);

bool soccer_view_fill(int32_t x, int32_t y, uint32_t w, uint32_t h, uint32_t color);
bool soccer_view_text(int32_t x, int32_t y, const char *label, uint32_t color);
void soccer_view_digits(char *out, int32_t value);
bool soccer_view_title(const char *mode);
bool soccer_view_present(void);
bool soccer_view_program(int32_t x, int32_t y, uint32_t width, const char *title,
                         const char *program, int32_t rows, uint32_t color);
bool soccer_replay(const SoccerSelection *selection);
int32_t soccer_view_primitive_count(void);
bool soccer_view_primitive(int32_t index);

bool soccer_pitch_setup(void);
bool soccer_pitch_show(void);
bool soccer_pitch_draw(const SoccerMatch *match);
void soccer_music_open(void);
void soccer_music_close(void);
void soccer_music_toggle(void);
void soccer_music_event(SoccerEvent event);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
