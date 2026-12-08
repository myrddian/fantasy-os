/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "repl_start.h"
#include "heap.h"
#include "module.h"

#include <cons32.h>
#include <string.h>

static uint32_t pair_pages_option(const char *text)
{
    uint32_t pages = 0;
    for (; *text != 0; text++) {
        if (*text < '0' || *text > '9' || pages > LISP_MAX_PAIR_PAGES) {
            return 0;
        }
        pages = pages * 10u + (uint32_t)(*text - '0');
    }
    return pages <= LISP_MAX_PAIR_PAGES ? pages : 0;
}

bool lisp_repl_options(int32_t argc, char **argv, LispReplOptions *options)
{
    int32_t first = 1;
    options->pages = LISP_PAIR_PAGES;
    options->debugger = true;
    if (argc > first && strcmp(argv[first], "--no-debugger") == 0) {
        options->debugger = false;
        first++;
    }
    if (argc > first && strcmp(argv[first], "--pair-pages") == 0) {
        options->pages = argc > first + 1 ? pair_pages_option(argv[first + 1]) : 0;
        if (options->pages == 0) {
            cons32_puts("LISP: --pair-pages needs 1 to 1024 pages\n");
            return false;
        }
        first += 2;
    }
    options->mode = LISP_REPL;
    if (first < argc && strcmp(argv[first], "--batch") == 0) {
        options->mode = LISP_BATCH;
        first++;
        if (argc - first < 1 || argc - first > 2) {
            cons32_puts("usage: lisp --batch SOURCE [REPORT]\n");
            return false;
        }
    } else if (first < argc && strcmp(argv[first], "--repl") == 0) {
        first++;
    } else if (first < argc && strcmp(argv[first], "--seed") != 0 &&
               strcmp(argv[first], "--bootstrap") != 0) {
        options->mode = LISP_SCRIPT;
        if (strcmp(argv[first], "--") == 0) {
            first++;
            if (first == argc) {
                cons32_puts("usage: lisp SOURCE [ARG...]\n");
                return false;
            }
        }
    }
    options->first = first;
    return true;
}

bool lisp_repl_source_world(LispWorld *world, int32_t count, char **sources, bool announce)
{
    bool seed = count > 0 && strcmp(sources[0], "--seed") == 0;
    if (!seed && !lisp_load_source(world, "/LISP/PRELUDE.LSP")) {
        Print("Error: %s\n", world->error);
        return false;
    }
    bool native_boot = count == 0;
    if (native_boot && announce) {
        cons32_puts("Starting native Lisp...\n");
    }
    bool ready =
        native_boot ? lisp_compiler_start(world) : lisp_load_source(world, "/LISP/CONDITIONS.LSP");
    if (!ready) {
        Print("Error: %s\n", world->error);
        return false;
    }
    for (int32_t i = seed ? 1 : 0; i < count; i++) {
        bool bootstrap = strcmp(sources[i], "--bootstrap") == 0;
        bool ok = bootstrap ? lisp_compiler_bootstrap(world) : lisp_load_source(world, sources[i]);
        if (!ok) {
            Print("Error: %s\n", world->error);
            return false;
        }
        native_boot = native_boot || bootstrap;
    }
    if (native_boot && (!lisp_compiler_library(world, "/LISP/PRELUDE.LSP", "/LISP/PRE.B2") ||
                        !lisp_compiler_library(world, "/LISP/CONDITIONS.LSP", "/LISP/COND.B2"))) {
        Print("Error: %s\n", world->error);
        return false;
    }
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
