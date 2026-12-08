/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "make.h"

#include "sys.h"

/* Stamps and the out-of-date rule (spec/tools/make-v1.md#rebuilding): the FAT v2 change stamp
 * on CONS-32 and the modification time on the host, through sys_stamp. */

int stamps_exists(const char *path)
{
    unsigned int stamp;

    return sys_stamp(path, &stamp) == 0;
}

/* Missing, older than a dependency, or needing a dependency target that was out of date or has
 * no file. */
int stamps_out_of_date(const Make *m, const Target *t)
{
    const Rule *rule = &m->rules[t->rule];
    unsigned int mine;
    int i;

    if (sys_stamp(t->name, &mine) != 0) {
        return 1;
    }
    for (i = 0; i < rule->dep_count; i++) {
        const char *dep = rule->deps[i];
        int k = graph_find(m, dep);
        unsigned int theirs;

        if (k >= 0 && m->targets[k].out_of_date) {
            return 1;
        }
        if (sys_stamp(dep, &theirs) != 0 || theirs > mine) {
            return 1;
        }
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
