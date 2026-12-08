/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef ROBO_MAZE_BUTTON_H
#define ROBO_MAZE_BUTTON_H

#include <stdbool.h>

typedef struct RmButton {
    int x, row, width;
    const char *label;
} RmButton;

enum ButtonState { BUTTON_READY, BUTTON_SELECTED, BUTTON_DISABLED };

/* Button labels can use these four direction icons in addition to ASCII. */
#define RM_ARROW_UP "\1"
#define RM_ARROW_DOWN "\2"
#define RM_ARROW_RIGHT "\3"
#define RM_ARROW_LEFT "\4"

bool rm_button_font(void);
bool rm_button_draw(const RmButton *button, enum ButtonState state);
void rm_button_press(const RmButton *button);
void rm_button_release(void);
void rm_button_tick(void);
bool rm_button_hit(const RmButton *button, int col, int row);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
