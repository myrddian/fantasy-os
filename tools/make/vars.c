/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "make.h"

#include <stdlib.h>
#include <string.h>

/* Variables: NAME = value, and the expansion of $(NAME) and $$ (spec/tools/make-v1.md#syntax). */

static int is_name_char(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' ||
           c == '.';
}

int vars_name_ok(const char *name)
{
    size_t i;

    for (i = 0; name[i] != '\0'; i++) {
        if (!is_name_char(name[i])) {
            return 0;
        }
    }
    return i > 0;
}

/* The index of the variable with the length bytes at name, or -1. */
static int find(const Make *m, const char *name, size_t length)
{
    int i;

    for (i = 0; i < m->var_count; i++) {
        const char *have = m->vars[i].name;

        if (strncmp(have, name, length) == 0 && have[length] == '\0') {
            return i;
        }
    }
    return -1;
}

void vars_define(Make *m, const char *name, const char *value)
{
    int i = find(m, name, strlen(name));

    if (i >= 0) {
        free(m->vars[i].value);
        m->vars[i].value = make_copy(value, strlen(value));
        return;
    }
    if (m->var_count == MAKE_VARS_MAX) {
        make_fail(m, "more than 64 variables", NULL);
    }
    m->vars[m->var_count].name = make_copy(name, strlen(name));
    m->vars[m->var_count].value = make_copy(value, strlen(value));
    m->var_count++;
}

/* Appends the value of $(NAME), whose name starts at text, and returns the bytes it used. */
static size_t expand_reference(const Make *m, const char *text, Buffer *out)
{
    const char *close = strchr(text, ')');
    size_t length;
    char *name;
    int i;

    if (close == NULL) {
        make_fail(m, "unterminated '$('", NULL);
    }
    length = (size_t)(close - text);
    i = find(m, text, length);
    if (i < 0) {
        name = make_copy(text, length);
        make_fail(m, "undefined variable '", name, "'", NULL);
    }
    buf_puts(out, m->vars[i].value);
    return length + 1u;
}

void vars_expand(const Make *m, const char *text, Buffer *out)
{
    size_t start = out->len;
    size_t i = 0;

    while (text[i] != '\0') {
        if (text[i] != '$') {
            buf_putc(out, text[i]);
            i++;
        } else if (text[i + 1] == '$') {
            buf_putc(out, '$');
            i += 2;
        } else if (text[i + 1] == '(') {
            i += 2;
            i += expand_reference(m, text + i, out);
        } else {
            make_fail(m, "'$' must start $(NAME) or $$", NULL);
        }
        if (out->len - start > MAKE_EXPANDED_MAX) {
            make_fail(m, "line longer than 4096 bytes after expansion", NULL);
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
