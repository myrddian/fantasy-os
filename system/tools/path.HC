/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// The tools' path helpers (ADR 0015): joining, last names, cp's and mv's targets and canonical
// paths for same-file checks. Static, as tool.HC's helpers are.
#ifndef PATH_HC
#define PATH_HC

#include "tool.HC"

#define TOOL_PATH_SCRATCH (16 * 41 + 1) // up to 16 FAT names before resolving ..

// Joins dir and name with one / between them into out. Returns false when it does not fit cap.
static Bool ToolJoin(const U8 *dir, const U8 *name, U8 *out, U32 cap)
{
    U32 dir_length = strlen(dir);
    U32 length = strlen(name);
    U32 slash = dir_length > 0 && dir[dir_length - 1] != '/';

    if (dir_length + slash + length >= cap) {
        return false;
    }
    memcpy(out, dir, dir_length);
    if (slash) {
        out[dir_length++] = '/';
    }
    memcpy(out + dir_length, name, length + 1);
    return true;
}

// Drops the trailing slashes of an operand in place, but not the path "/" itself, because the
// kernel refuses a path that ends in /. Every tool does it to its path operands.
static U0 ToolTrim(U8 *path)
{
    U32 length = strlen(path);

    while (length > 1 && path[length - 1] == '/') {
        path[--length] = 0;
    }
}

// ToolTrim for each of argv[first] to argv[argc - 1].
static U0 ToolTrimAll(I32 argc, U8 **argv, I32 first)
{
    for (; first < argc; first++) {
        ToolTrim(argv[first]);
    }
}

// The last name of a path.
static const U8 *ToolBase(const U8 *path)
{
    const U8 *slash = strrchr(path, '/');

    return slash == NULL ? path : slash + 1;
}

// Where cp and mv put src for dst: dst/basename(src) when dst is an existing directory, else dst.
static Bool ToolTarget(const U8 *src, const U8 *dst, U8 *out, U32 cap)
{
    if (ToolIsDir(dst)) {
        return ToolJoin(dst, ToolBase(src), out, cap);
    }
    return ToolJoin("", dst, out, cap);
}

// Appends one name of a path to the canonical path in out, resolving . and .. as the kernel does,
// lexically, with .. at the root staying at the root.
static Bool ToolCanonName(U8 *out, const U8 *name, U32 length)
{
    U32 used = strlen(out);

    if (length == 0 || (length == 1 && name[0] == '.')) {
        return true;
    }
    if (length == 2 && name[0] == '.' && name[1] == '.') {
        U8 *slash = strrchr(out, '/');

        if (slash == out) {
            out[1] = 0;
        } else {
            *slash = 0;
        }
        return true;
    }
    if (used + (used > 1) + length >= TOOL_PATH_SCRATCH) {
        return false;
    }
    if (used > 1) {
        out[used++] = '/';
    }
    memcpy(out + used, name, length);
    out[used + length] = 0;
    return true;
}

// The absolute path that path names from the current directory, with . and .. resolved, into out
// of TOOL_PATH_MAX bytes. Returns false when it does not fit.
static Bool ToolCanon(const U8 *path, U8 *out)
{
    U8 resolved[TOOL_PATH_SCRATCH];
    const U8 *names[2];
    I32 part;

    names[0] = path[0] == '/' ? "/" : DirCurrent();
    names[1] = path;
    strcpy(resolved, "/");
    for (part = 0; part < 2; part++) {
        const U8 *at = names[part];

        while (*at != 0) {
            const U8 *end = strchr(at, '/');
            U32 length = end == NULL ? strlen(at) : end - at;

            if (!ToolCanonName(resolved, at, length)) {
                return false;
            }
            at += end == NULL ? length : length + 1;
        }
    }
    if (strlen(resolved) >= TOOL_PATH_MAX) {
        return false;
    }
    strcpy(out, resolved);
    return true;
}

// Whether a and b are equal, ignoring the case of a-z as the disk does.
static Bool ToolSameText(const U8 *a, const U8 *b)
{
    for (;; a++, b++) {
        U8 x = *a >= 'a' && *a <= 'z' ? *a - 'a' + 'A' : *a;
        U8 y = *b >= 'a' && *b <= 'z' ? *b - 'a' + 'A' : *b;

        if (x != y) {
            return false;
        }
        if (x == 0) {
            return true;
        }
    }
}

// Whether a and b name the same entry: their canonical paths are equal but for case. exact says
// whether they are equal in case too.
static Bool ToolSamePath(const U8 *a, const U8 *b, Bool *exact)
{
    U8 first[TOOL_PATH_MAX];
    U8 second[TOOL_PATH_MAX];

    if (!ToolCanon(a, first) || !ToolCanon(b, second)) {
        return false;
    }
    *exact = strcmp(first, second) == 0;
    return ToolSameText(first, second);
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
