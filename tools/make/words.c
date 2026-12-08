/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "make.h"

#include <stdlib.h>

/* Words: the targets and dependencies of a rule line and the program and arguments of a
 * command, separated by runs of spaces and tabs. */

static int is_blank(char c)
{
    return c == ' ' || c == '\t';
}

int words_split(const char *text, char **out, int max)
{
    int count = 0;
    size_t i = 0;

    for (;;) {
        size_t start;

        while (is_blank(text[i])) {
            i++;
        }
        if (text[i] == '\0') {
            return count;
        }
        if (count == max) {
            words_free(out, count);
            return -1;
        }
        start = i;
        while (text[i] != '\0' && !is_blank(text[i])) {
            i++;
        }
        out[count] = make_copy(text + start, i - start);
        count++;
    }
}

void words_free(char **words, int count)
{
    int i;

    for (i = 0; i < count; i++) {
        free(words[i]);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
