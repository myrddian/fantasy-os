/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef ROBO_MAZE_LAYOUTS_H
#define ROBO_MAZE_LAYOUTS_H

#include "factory.h"

static const char *floor_names[] = {
    "Dispatch Bay", "Switchback", "Parcel Sorter", "Gear Works", "Quench Tanks", "Night Shift",
};

/* Three-by-three interiors; the generator adds walls and cuts ports at the middle
 * of each 5x5 room's edges. Gears on the main cross can be crossed by waiting to
 * face the right way. A belt on a spoke has a side aisle for the return trip. */
static const char *room_sets[][4] = {
    {"#><"
     "..."
     ">..",
     "v.v"
     "^.."
     "...",
     "..."
     "..v"
     ">.^",
     ".><"
     "..."
     "><."},
    {".+."
     "+.+"
     "#..",
     "!+."
     "..+"
     "..#",
     "#.+"
     "+.."
     ".+#",
     ".+#"
     "..."
     "+.+"},
    {"!.!"
     "..."
     "...",
     "!.!"
     "..."
     ".+!",
     "!.!"
     "+.."
     "#.!",
     ".+!"
     "..+"
     "!.#"},
    {".><"
     "+.."
     "!.#",
     ">.."
     "..+"
     "!..",
     "#.!"
     "+.."
     "><.",
     "!.."
     "..+"
     "><."},
};

/* Dispatch and Switchback use open spokes so the first sensors are easy to read. */
static const char *dispatch_rooms[] = {
    "#.#"
    "..."
    "...",
    "..."
    "..."
    "#.#",
    "#.."
    "..."
    "..+",
    "+.#"
    "..."
    "...",
};

static const char *switchback_rooms[] = {
    "#.#"
    "..."
    ".+.",
    ".+."
    "..."
    "#.#",
    "#.."
    "..+"
    "..#",
    "#.+"
    "..."
    "+.#",
};

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
