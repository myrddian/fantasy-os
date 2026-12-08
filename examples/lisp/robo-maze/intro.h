/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef ROBO_MAZE_INTRO_H
#define ROBO_MAZE_INTRO_H

#include "lisp.h"

enum IntroChoice { INTRO_WAIT = -2, INTRO_ERROR = -1, INTRO_QUIT, INTRO_NEW, INTRO_RESUME };
enum IntroChoice rm_intro(LispWorld *world);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
