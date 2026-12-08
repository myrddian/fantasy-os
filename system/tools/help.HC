/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// help [NAME]: prints the page /SYS/HELP/NAME.TXT, with NAME in upper case, or the index
// /SYS/HELP/INDEX.TXT when there is no NAME. A NAME without a page is the error
// error: no help for 'NAME', and exit 1, as is a usage error.
#include "tool.HC"
#include "path.HC"

#define HELP_USAGE "help [NAME]"
#define HELP_DIR "/SYS/HELP"
#define HELP_NAME_MAX 40 // a FAT v2 name's length
#define HELP_SUFFIX ".TXT"

// Puts the path of NAME's page in out: its upper-case NAME and .TXT in HELP_DIR. Returns false
// for a name that no page can have: an empty or long one, or one with a /.
static Bool HelpPath(const U8 *name, U8 *out, U32 cap)
{
    U8 file[HELP_NAME_MAX + sizeof(HELP_SUFFIX)];
    U32 length = strlen(name);
    U32 i;

    if (length == 0 || length > HELP_NAME_MAX || strchr(name, '/') != NULL) {
        return false;
    }
    for (i = 0; i < length; i++) {
        U8 c = name[i];

        file[i] = c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
    }
    memcpy(file + length, HELP_SUFFIX, sizeof(HELP_SUFFIX));
    return ToolJoin(HELP_DIR, file, out, cap);
}

I32 main(I32 argc, U8 **argv)
{
    U8 path[TOOL_PATH_MAX];
    const U8 *name = "index";
    U8 *text;
    U32 size;
    U32 flags;
    I32 first = ToolOptions(argc, argv, "", &flags);

    if (first < 0 || argc - first > 1) {
        return ToolUsage(HELP_USAGE);
    }
    if (argc - first == 1) {
        name = argv[first];
    }
    if (!HelpPath(name, path, sizeof(path)) || ToolReadAll(path, &text, &size) < 0) {
        "error: no help for '%s'\n", name;
        return 1;
    }
    "%s", text;
    free(text);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
