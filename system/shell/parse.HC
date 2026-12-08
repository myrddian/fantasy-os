/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Tokenize the whole line before anything runs. All decoded words share one packed buffer.
#define PIPE_STAGES 8

class ShellStage {
    I32 first;
    I32 argc;
    Bool background;
};

class ShellLine {
    U8 words[LINE_MAX + 1];
    U8 *argv[ARGS_MAX];
    class ShellStage stages[PIPE_STAGES];
    U8 *output;
    Bool append;
    Bool background;
};

static Bool Escaped(U8 c, U8 quote)
{
    if (quote == '"') {
        return c == '"' || c == '\\';
    }
    return quote == 0 &&
           (c == ' ' || c == '|' || c == '>' || c == '&' || c == '\'' || c == '"' || c == '\\');
}

static U8 *ReadWord(U8 *read, U8 **write)
{
    U8 quote = 0;

    while (*read != 0) {
        U8 c = *read;
        if (quote == 0 && (c == ' ' || c == '|' || c == '>')) {
            break;
        }
        read++;
        if (quote != 0 && c == quote) {
            quote = 0;
        } else if (quote == 0 && (c == '\'' || c == '"')) {
            quote = c;
        } else {
            if (c == '\\' && Escaped(*read, quote)) {
                c = *read++;
            }
            *(*write)++ = c;
        }
    }
    *(*write)++ = 0;
    return quote == 0 ? read : NULL;
}

static Bool ParseOutput(U8 *read, U8 *write, class ShellLine *line)
{
    line->append = *read == '>';
    if (line->append) {
        read++;
    }
    while (*read == ' ') {
        read++;
    }
    U8 *start = read;
    line->output = write;
    read = ReadWord(read, &write);
    if (read == NULL) {
        "error: unclosed quote\n";
        return false;
    }
    Bool bare_ampersand = *start == '&' && read == start + 1;
    while (*read == ' ') {
        read++;
    }
    if (*read == '&' && (read[1] == 0 || read[1] == ' ')) {
        line->background = true;
        read++;
        while (*read == ' ') {
            read++;
        }
    }
    if (line->output[0] == 0 || bare_ampersand || *read != 0) {
        "error: output redirection needs one final file path\n";
        return false;
    }
    return true;
}

static I32 ParseLine(U8 *read, class ShellLine *line)
{
    U8 *write = line->words;
    I32 count = 1;
    I32 argc = 0;
    class ShellStage *stage = line->stages;

    while (*read != 0) {
        if (*read == ' ') {
            read++;
        } else if (*read == '|') {
            if (count == PIPE_STAGES) {
                "error: a pipeline can have up to %d commands\n", PIPE_STAGES;
                return 0;
            }
            stage = &line->stages[count++];
            stage->first = argc;
            read++;
        } else if (*read == '>') {
            if (stage->argc == 0 || stage->background) {
                "error: output redirection needs a foreground command\n";
                return 0;
            }
            return ParseOutput(read + 1, write, line) ? count : 0;
        } else {
            U8 *start = read;
            line->argv[argc++] = write;
            stage->argc++;
            read = ReadWord(read, &write);
            if (read == NULL) {
                "error: unclosed quote\n";
                return 0;
            }
            stage->background = *start == '&' && read == start + 1;
        }
    }
    return count;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
