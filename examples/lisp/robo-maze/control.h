/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef ROBO_MAZE_CONTROL_H
#define ROBO_MAZE_CONTROL_H

#include "lisp.h"

#define RM_MESSAGE_BYTES 128

LispValue rm_eval(LispWorld *world, const char *form);
LispValue rm_binding(LispWorld *world, const char *name);
const char *rm_installed_source(LispWorld *world);
bool rm_install_source(LispWorld *world, const char *source, char *message, int *fault);
bool rm_source_known(LispWorld *world);
void rm_report(char *out, const char *prefix, const char *detail);
bool rm_render_world(LispWorld *world, int32_t event, bool running);
int rm_game(LispWorld *world, bool warm);
int rm_decision(LispWorld *world, char *message);
int rm_deferred_control(void);
void rm_board_reset(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
