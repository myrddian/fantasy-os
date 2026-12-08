/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fs.h"

#include <string.h>

/* Names and paths (spec/disk/fat-v2.md#names-and-paths). A name is 1 to 40 bytes, each in 20-7E
 * and not /, kept as written and compared without regard to the case of a-z (entry.c). A path
 * that starts with / is absolute, and any other is relative to a current directory. Its
 * components are separated by single slashes, and . and .. are resolved lexically before any
 * lookup: .. drops the name before it, and at the root it stays at the root. A resolved path's
 * canonical form must fit a current directory, DIR_PATH_MAX bytes with its NUL. */

#define NAME_FIRST_BYTE 0x20u
#define NAME_LAST_BYTE 0x7Eu

/* Copies the length bytes at text into the name's 40 bytes, padded with NULs. */
static int32_t parse_name(const char *text, uint32_t length, uint8_t *name)
{
    uint32_t i;

    if (length < 1 || length > NAME_BYTES) {
        return KERR_INVALID;
    }
    memset(name, 0, NAME_BYTES);
    for (i = 0; i < length; i++) {
        uint8_t c = (uint8_t)text[i];

        if (c < NAME_FIRST_BYTE || c > NAME_LAST_BYTE) {
            return KERR_INVALID;
        }
        name[i] = c;
    }
    return 0;
}

/* The length of a NUL-padded name. */
uint32_t path_name_length(const uint8_t *name)
{
    uint32_t length = 0;

    while (length < NAME_BYTES && name[length] != 0) {
        length++;
    }
    return length;
}

/* Adds one component of length bytes to out. */
static int32_t add_component(const char *text, uint32_t length, KPath *out)
{
    bool dot = length == 1 && text[0] == '.';
    bool dot_dot = length == 2 && memcmp(text, "..", 2) == 0;

    if (length == 0) {
        return KERR_INVALID;
    }
    out->creatable = !dot && !dot_dot;
    if (dot_dot && out->count > 0) {
        out->count--;
    }
    if (dot || dot_dot) {
        return 0;
    }
    if (out->count == PATH_DEPTH) {
        return KERR_INVALID;
    }
    out->count++;
    return parse_name(text, length, out->names[out->count - 1]);
}

/* Adds the components of text, which are separated by single slashes, to out. */
static int32_t add_components(const char *text, KPath *out)
{
    for (;;) {
        const char *slash = strchr(text, '/');
        uint32_t length = slash == NULL ? (uint32_t)strlen(text) : (uint32_t)(slash - text);
        int32_t result = add_component(text, length, out);

        if (result != 0 || slash == NULL) {
            return result;
        }
        text = slash + 1;
    }
}

/* The length of path's canonical form without its NUL. */
uint32_t path_length(const KPath *path)
{
    uint32_t length = path->count == 0 ? 1 : 0;
    uint32_t i;

    for (i = 0; i < path->count; i++) {
        length += 1 + path_name_length(path->names[i]);
    }
    return length;
}

/* Resolves path against cwd, a canonical absolute path, into out. */
int32_t path_parse(const char *cwd, const char *path, KPath *out)
{
    int32_t result = 0;

    out->count = 0;
    out->creatable = false;
    if (path[0] == '/') {
        result = path[1] == 0 ? 0 : add_components(path + 1, out);
    } else {
        if (cwd[1] != 0) {
            result = add_components(cwd + 1, out);
        }
        if (result == 0) {
            result = add_components(path, out);
        }
    }
    if (result == 0 && path_length(out) > PATH_BYTES) {
        result = KERR_INVALID;
    }
    return result;
}

/* Writes the canonical absolute path, at most DIR_PATH_MAX bytes with its NUL. */
void path_format(const KPath *path, char *out)
{
    uint32_t length = 0;
    uint32_t i;

    for (i = 0; i < path->count; i++) {
        uint32_t name = path_name_length(path->names[i]);

        out[length++] = '/';
        memcpy(out + length, path->names[i], name);
        length += name;
    }
    if (length == 0) {
        out[length++] = '/';
    }
    out[length] = 0;
}

/* Writes an entry's listing text, its name as stored and a / for a directory, with a NUL, and
 * returns its length without the NUL. At most 41 bytes and the NUL. */
uint32_t path_entry_text(const DirEntry *entry, char *out)
{
    uint32_t length = path_name_length(entry->name);

    memcpy(out, entry->name, length);
    if (entry->is_dir) {
        out[length++] = '/';
    }
    out[length] = 0;
    return length;
}

/* Whether a NUL-padded name is . or .. */
bool path_is_dot(const uint8_t *name)
{
    return name[0] == '.' && (name[1] == 0 || (name[1] == '.' && name[2] == 0));
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
