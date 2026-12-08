/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Completion on the command line (GUI plan G2 Task 4). Tab completes the word before the cursor:
// - the first word, when it has no /, from the built-ins, the saved commands and the programs
//   (files without a dot) of /BIN, /DEMO and /HOME/<user>/BIN, written in lower case;
// - a word with a / from the names in its directory, as the disk stores them;
// - any other word from the names in the current directory.
// Names match case-insensitively. One match completes whole, with a space after it unless it is a
// directory, whose name ends in /. Several complete to their longest common start.

#define COMPLETE_LIST_MAX 4096

static U8 complete_list[COMPLETE_LIST_MAX];

class Completion {
    U8 *prefix;    // the typed start of the name
    I32 length;    // its length
    Bool lower;    // matches are written in lower case
    Bool programs; // only files without a dot match
    I32 count;     // different matches so far
    U8 first[GUI_PATH_MAX]; // the first match
    U8 best[GUI_PATH_MAX];  // the matches' longest common start
};

static U8 CompleteLower(U8 c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

// Whether the first length bytes of a and b are equal, ignoring case.
static Bool CompleteSame(U8 *a, U8 *b, I32 length)
{
    I32 i;

    for (i = 0; i < length; i++) {
        if (CompleteLower(a[i]) != CompleteLower(b[i])) {
            return false;
        }
    }
    return true;
}

// Offers the length bytes at name, which match when they start with the typed prefix. A name
// equal to the first match is the same match, from another directory.
static U0 CompleteOffer(class Completion *c, U8 *name, I32 length)
{
    I32 i;

    if (length < c->length || length >= GUI_PATH_MAX - 1 ||
        !CompleteSame(name, c->prefix, c->length)) {
        return;
    }
    if (c->programs && (name[length - 1] == '/' || memchr(name, '.', length))) {
        return;
    }
    if (c->count == 0) {
        for (i = 0; i < length; i++) {
            c->first[i] = c->lower ? CompleteLower(name[i]) : name[i];
        }
        c->first[length] = 0;
        strcpy(c->best, c->first);
        c->count = 1;
        return;
    }
    if (strlen(c->first) == length && CompleteSame(c->first, name, length)) {
        return;
    }
    i = 0;
    while (c->best[i] && i < length && CompleteLower(c->best[i]) == CompleteLower(name[i])) {
        i++;
    }
    c->best[i] = 0;
    c->count++;
}

// Offers each name in the directory at path, as DirList lists them, one a line.
static U0 CompleteDir(class Completion *c, const U8 *path)
{
    U8 *name = complete_list;
    U8 *end;

    if (DirList(path, complete_list, COMPLETE_LIST_MAX) < 0) {
        return;
    }
    while (*name) {
        end = strchr(name, '\n');
        if (end == NULL) {
            break;
        }
        CompleteOffer(c, name, end - name);
        name = end + 1;
    }
}

// Offers the built-ins, the saved commands and the programs, in lower case.
static U0 CompleteCommand(class GuiState *g, class Completion *c)
{
    U8 bin[GUI_PATH_MAX];
    I32 i;

    c->lower = true;
    for (i = 0; CommandBuiltin(i) != NULL; i++) {
        CompleteOffer(c, CommandBuiltin(i), strlen(CommandBuiltin(i)));
    }
    for (i = 0; i < g->saved_count; i++) {
        CompleteOffer(c, g->saved[i].name, strlen(g->saved[i].name));
    }
    c->programs = true;
    CompleteDir(c, "/BIN");
    CompleteDir(c, "/DEMO");
    strcpy(bin, g->home);
    strcat(bin, "/BIN");
    CompleteDir(c, bin);
}

// Offers the names for the word of length bytes at word, the first word when first is set.
// Returns how many of the word's bytes stay before the match: through its last /, or none.
static I32 CompleteWord(class GuiState *g, class Completion *c, U8 *word, I32 length, Bool first)
{
    U8 dir[GUI_PATH_MAX];
    I32 slash = length - 1;

    while (slash >= 0 && word[slash] != '/') {
        slash--;
    }
    c->prefix = word + slash + 1;
    c->length = length - slash - 1;
    if (slash < 0 && first) {
        CompleteCommand(g, c);
    } else if (slash < 0) {
        CompleteDir(c, DirCurrent());
    } else if (slash < GUI_PATH_MAX) {
        memcpy(dir, word, slash > 0 ? slash : 1);
        dir[slash > 0 ? slash : 1] = 0;
        CompleteDir(c, dir);
    }
    return slash + 1;
}

// Completes the word that ends at cursor in line, writing the new line to out. Returns the new
// cursor, after the completion, or -1 when nothing matches or the result would not fit.
static I32 Complete(class GuiState *g, U8 *line, I32 cursor, U8 *out)
{
    class Completion c;
    I32 start = cursor;
    I32 keep;
    I32 length;
    I32 at;
    I32 i;

    while (start > 0 && line[start - 1] != ' ') {
        start--;
    }
    i = 0;
    while (i < start && line[i] == ' ') {
        i++;
    }
    memset(&c, 0, sizeof(c));
    keep = start + CompleteWord(g, &c, line + start, cursor - start, i == start);
    if (c.count == 0) {
        return -1;
    }
    length = strlen(c.best);
    if (c.count == 1 && (length == 0 || c.best[length - 1] != '/')) {
        c.best[length++] = ' ';
        c.best[length] = 0;
    }
    if (keep + length + strlen(line + cursor) > GUI_CMDLINE_MAX || length >= GUI_PATH_MAX) {
        return -1;
    }
    memcpy(out, line, keep);
    strcpy(out + keep, c.best);
    at = keep + length;
    strcpy(out + at, line + cursor);
    return at;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
