/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "make.h"

#include "sys.h"

#include <string.h>

/*
 * make [-f FILE] [TARGET] (spec/tools/make-v1.md). Reads FILE, MAKEFILE by default, and builds
 * TARGET, the first rule's first target by default. Exits 0 when it is up to date or rebuilt, and
 * 1 on any error.
 */

static const char usage[] = "usage: make [-f FILE] [TARGET]\n";

/* Sets *file and *target from the arguments. Returns 0 on a usage error. */
static int parse_args(int argc, char **argv, const char **file, const char **target)
{
    int i;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-f") == 0 && i + 1 < argc) {
            i++;
            *file = argv[i];
        } else if (argv[i][0] == '-' || *target != NULL) {
            return 0;
        } else {
            *target = argv[i];
        }
    }
    return 1;
}

int main(int argc, char **argv)
{
    static Make m;
    const char *file = "MAKEFILE";
    const char *target = NULL;
    char *text;
    size_t size;

    buf_tool_name = "make";
    if (!parse_args(argc, argv, &file, &target)) {
        sys_diag(usage);
        return 1;
    }
    text = sys_read_file(file, &size);
    if (text == NULL) {
        make_fail(NULL, "cannot read '", file, "'", NULL);
    }
    memset(&m, 0, sizeof m);
    m.file = file;
    parse_file(&m, text, size);
    graph_make(&m, target);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
