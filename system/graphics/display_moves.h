/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef DISPLAY_MOVES_H
#define DISPLAY_MOVES_H

#include "copblit.h"

typedef bool (*DemoMoveFn)(uint32_t line, uint32_t target, uint32_t value);

/* Every move of the demo's display Copper list, in line order; false once `each` refuses one. */
bool demo_display_moves(DemoMoveFn each);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
