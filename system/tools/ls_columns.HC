/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// ls's three layouts, included by ls.HC: names in columns, one per line, and the long form.

// Prints a name, with a / after a directory's.
static U0 LsName(class LsEntry *e)
{
    if (e->is_dir) {
        "%s/", e->name;
    } else {
        "%s", e->name;
    }
}

static I32 LsShownLength(class LsEntry *e)
{
    return strlen(e->name) + (e->is_dir ? 1 : 0);
}

// Names in columns that fill down, then across. A column is as wide as the longest name and 2
// more, there are as many columns as fit in width and at least 1, and no row has trailing spaces.
static U0 LsColumns(class LsEntry *e, I32 n, I32 width)
{
    I32 column = 2;
    I32 columns;
    I32 rows;
    I32 i;
    I32 row;

    for (i = 0; i < n; i++) {
        I32 length = LsShownLength(&e[i]) + 2;

        if (length > column) {
            column = length;
        }
    }
    columns = width / column;
    if (columns < 1) {
        columns = 1;
    }
    rows = (n + columns - 1) / columns;
    for (row = 0; row < rows; row++) {
        for (i = row; i < n; i += rows) {
            LsName(&e[i]);
            if (i + rows < n) {
                LsPad(column - LsShownLength(&e[i]));
            }
        }
        "\n";
    }
}

// One name per line.
static U0 LsLines(class LsEntry *e, I32 n)
{
    I32 i;

    for (i = 0; i < n; i++) {
        LsName(&e[i]);
        "\n";
    }
}

// One line per entry: d or -, the size text and the stamp, each right-aligned to the widest, and
// the name without a /.
static U0 LsLong(class LsEntry *e, I32 n)
{
    U8 text[LS_SIZE_TEXT];
    U8 digits[12];
    I32 size_width = 0;
    I32 stamp_width = 0;
    I32 i;

    for (i = 0; i < n; i++) {
        I32 length;

        LsSizeText(e[i].size, e[i].is_dir, text);
        length = strlen(text);
        size_width = length > size_width ? length : size_width;
        length = LsDigits(e[i].stamp, digits);
        stamp_width = length > stamp_width ? length : stamp_width;
    }
    for (i = 0; i < n; i++) {
        LsSizeText(e[i].size, e[i].is_dir, text);
        "%c ", e[i].is_dir ? 'd' : '-';
        LsPad(size_width - strlen(text));
        "%s  ", text;
        LsPad(stamp_width - LsDigits(e[i].stamp, digits));
        "%u  %s\n", e[i].stamp, e[i].name;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
