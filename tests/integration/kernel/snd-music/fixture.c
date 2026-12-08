/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fixture.h"

#include <string.h>

bool load_score(const char *path)
{
    uint32_t omitted = 0xffffffffu;

    CHECK(snd_mod_load_begin(path) == OK);
    for (uint32_t step = 0; step < 80; step++) {
        Cons32DeviceStatus status = snd_mod_load_step(&omitted);

        if (status == OK) {
            return omitted == 0;
        }
        CHECK(status == PENDING && omitted == 0xffffffffu);
    }
    return false;
}

int main(void)
{
    int32_t argc;
    char **argv = TaskArgv(&argc);
    bool result;

    if (snd_init() != OK) {
        return 1;
    }
    result = argc == 2 && strcmp(argv[1], "load") == 0 ? check_load() : check_transport();
    return result && snd_shutdown() == OK ? 81 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
