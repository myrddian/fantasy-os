/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "execution.h"
#include "heap.h"
#include "module.h"
#include "band.h"
#include "condition.h"
#include "debugger.h"
#include "device_bridge.h"
#include "repl_start.h"
#include "workbench.h"

#include <cons32.h>
#include <kernel.h>
#include <string.h>

typedef enum LineResult { LINE_OK, LINE_INVALID, LINE_QUIT } LineResult;

static LispWorld world;

#ifdef LISP_APPLICATION
bool lisp_application_start(LispWorld *world, bool prepare_only);
#endif

static void erase_echoed_char(void)
{
    int32_t x = 0;
    int32_t y = 0;
    int32_t width = CONS32_TEXT_COLUMNS;

    ConWhere(&x, &y);
    ConSize(&width, NULL);
    if (x > 0) {
        cons32_puts("\b \b");
    } else if (y > 0) {
        /* After a wrap, the last character is on the previous visible row. */
        ConGoto(width - 1, y - 1);
        cons32_putc(' ');
        ConGoto(width - 1, y - 1);
    }
}

static int32_t next_character(void)
{
    while (!KeyAvail() && (lisp_workers_pending(&world) || lisp_gc_pending(&world))) {
        if (!lisp_run_ready(&world)) {
            if (lisp_gc_pending(&world)) {
                lisp_gc_poll(&world);
            } else {
#if __CONS32_PROFILE__ && defined(LISP_DEVICE_BRIDGE)
                lisp_device_idle(&world);
#else
                TaskSleep(1);
#endif
            }
        }
    }
    return GetChar();
}

static LineResult read_line(char *line)
{
    uint32_t length = 0;
    bool invalid = false;
    for (;;) {
        int32_t c = next_character();
        if (c < 0 || c == 3) {
            cons32_putc('\n');
            return LINE_QUIT;
        }
        if (c == '\n' || c == '\r') {
            line[length] = 0;
            cons32_putc('\n');
            return invalid ? LINE_INVALID : LINE_OK;
        }
        if (invalid) {
            continue;
        }
        if (c == '\b' || c == 127) {
            if (length != 0) {
                do {
                    length--;
                } while (length != 0 && ((uint8_t)line[length] & 0xc0u) == 0x80u);
                erase_echoed_char();
            }
        } else {
            char bytes[4];
            uint32_t width = c >= ' ' ? lisp_utf8_encode((uint32_t)c, bytes) : 0;
            if (width == 0 || width > LISP_LINE - 1u - length) {
                invalid = true;
            } else {
                memcpy(line + length, bytes, width);
                length += width;
                lisp_echo_scalar((uint32_t)c);
            }
        }
    }
}

static bool read_debug_line(char *line)
{
    LineResult result = read_line(line);
    if (result == LINE_INVALID) {
        line[0] = 0;
    }
    return result != LINE_QUIT;
}

static void debug_world(LispWorld *current, LispProcess *process)
{
    lisp_debug_break(current, process, read_debug_line);
}

static void print_result(LispValue result)
{
    if (world.error == NULL && !world.debugger_aborted) {
        lisp_print(&world, result);
        cons32_putc('\n');
    }
}

static void evaluate_line(const char *line)
{
    LispValue form;
    world.error = NULL;
    world.debugger_aborted = false;
    if (strncmp(line, ":load ", 6) == 0) {
        if (lisp_native_definitions(&world)) {
            lisp_eval_source(&world, line + 6);
        } else {
            lisp_load_source(&world, line + 6);
        }
    } else if (strncmp(line, ":compile ", 9) == 0) {
        lisp_compile_source(&world, line + 9);
    } else if (strncmp(line, ":save ", 6) == 0) {
        lisp_band_save(&world, line + 6);
    } else if (!lisp_workbench_command(&world, line) && lisp_read(&world, line, &form)) {
        LispValue result = lisp_eval(&world, form, LISP_NIL, 0);
        print_result(result);
    }
    if (world.error != NULL) {
        Print("Error: %s\n", world.error);
    }
}

static int repl_loop(void)
{
    for (;;) {
        char line[LISP_LINE];
        cons32_puts("LISP> ");
        LineResult result = read_line(line);
        if (result == LINE_QUIT || (result == LINE_OK && strcmp(line, ":quit") == 0)) {
            return 0;
        }
        if (result == LINE_INVALID) {
            cons32_puts("Error: reader-error: expected a short UTF-8 line\n");
        } else {
            evaluate_line(line);
        }
    }
}

static void resume_world(LispWorld *current)
{
    print_result(lisp_wait_eval(current));
    if (current->error != NULL) {
        Print("Error: %s\n", current->error);
    }
    TaskExit(repl_loop());
}

static bool start_warm_entry(LispValue entry)
{
    LispValue call = lisp_cons(&world, entry, LISP_NIL);
    if (world.error == NULL) {
        lisp_eval(&world, call, LISP_NIL, 0);
    }
    if (world.error != NULL) {
        Print("Error: %s\n", world.error);
        return false;
    }
    return true;
}

int main(void)
{
    int32_t argc;
    char **argv = TaskArgv(&argc);
    LispReplOptions options;
    if (!lisp_repl_options(argc, argv, &options)) {
        return 1;
    }
    int32_t first = options.first;
    bool application = false;
#ifdef LISP_APPLICATION
    bool prepare_only = first + 1 == argc && strcmp(argv[first], "--prepare") == 0;
    application = first == argc || prepare_only;
#endif
    LispValue entry;
    bool warm = !application && first == argc && lisp_band_resume(&world, options.pages, &entry) == BAND_WARM;
    if (!warm && !lisp_init_with_pages(&world, options.pages)) {
        cons32_puts("LISP: cannot allocate its arenas\n");
        return 1;
    }
    if (!application && options.mode != LISP_REPL) {
        return lisp_run_program(&world, argc - first, argv + first, options.mode);
    }
    lisp_workbench_start(&world);
    if (!warm && !application && !lisp_repl_source_world(&world, argc - first, argv + first, true)) {
        return 1;
    }
#ifdef LISP_APPLICATION
    if (application) {
        if (!lisp_application_start(&world, prepare_only)) {
            Print("Error: %s\n", world.error);
            return 1;
        }
        if (prepare_only) {
            return 0;
        }
        if (!lisp_load_compiled(&world, "/LISP/COMP.B2")) {
            Print("Error: %s\n", world.error);
            return 1;
        }
    }
#endif
    if (options.debugger) {
        lisp_condition_start(&world);
        world.debugger = debug_world;
        world.resume_trap = resume_world;
    }
    if (warm) {
        if (!start_warm_entry(entry)) {
            return 1;
        }
        cons32_puts("CONS-32 Lisp warm REPL. Type :quit to leave.\n");
    } else {
        cons32_puts(lisp_native_definitions(&world) ? "CONS-32 Lisp native REPL. Type :quit to leave.\n"
                                                     : "CONS-32 Lisp bootstrap REPL. Type :quit to leave.\n");
    }
    return repl_loop();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
