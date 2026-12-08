/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "condition.h"
#include "output.h"
#include "program.h"
#include "workbench.h"

#include <cons32.h>
#include <kernel.h>
#include <stdlib.h>
#include <string.h>

/* Allow six JSON bytes for every byte of the longest path and preview. */
#define BATCH_REPORT_BYTES (6u * (LISP_PATH_BYTES + LISP_PREVIEW_BYTES) + 512u)

static LispPreview condition_report;

static void capture_condition(LispWorld *world, LispValue condition)
{
    const LispValue *fields = lisp_object(world, condition, LISP_CONDITION);
    if (fields != NULL) {
        lisp_preview_value(world, fields[CONDITION_REPORT], false, &condition_report);
    }
}

static char fold(char c)
{
    return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

static bool same_path(const char *left, const char *right)
{
    while (*left != 0 && fold(*left) == fold(*right)) {
        left++;
        right++;
    }
    return *left == 0 && *right == 0;
}

static void json_string(LispOutput *out, const char *text, uint32_t length)
{
    lisp_put_scalar(out, '"');
    while (length != 0) {
        uint32_t scalar;
        uint32_t width = lisp_utf8_decode(text, length, &scalar);
        if (width == 0) {
            scalar = 0xfffdu;
            width = 1;
        }
        if (scalar < 32u) {
            lisp_put_text(out, "\\u00");
            lisp_put_scalar(out, "0123456789abcdef"[scalar >> 4]);
            lisp_put_scalar(out, "0123456789abcdef"[scalar & 15u]);
        } else {
            if (scalar == '"' || scalar == '\\') {
                lisp_put_scalar(out, '\\');
            }
            lisp_put_scalar(out, scalar);
        }
        text += width;
        length -= width;
    }
    lisp_put_scalar(out, '"');
}

static bool write_report(LispWorld *world, const char *report, const char *source,
                         const LispSourceRun *run, bool ok, const LispPreview *value)
{
    char *bytes = malloc(BATCH_REPORT_BYTES);
    if (bytes == NULL) {
        return false;
    }
    LispOutput json = {
        .world = world, .bytes = bytes, .capacity = BATCH_REPORT_BYTES, .preview = true};
    lisp_put_text(&json, ok ? "{\"schema\":1,\"ok\":true,\"source\":"
                            : "{\"schema\":1,\"ok\":false,\"source\":");
    json_string(&json, source, (uint32_t)strlen(source));
    lisp_put_text(&json, ",\"sourceVersion\":");
    if (run->version == 0) {
        lisp_put_text(&json, "null");
    } else {
        lisp_put_unsigned(&json, run->version, 10);
    }
    lisp_put_text(&json, ",\"forms\":");
    lisp_put_unsigned(&json, run->forms, 10);
    if (ok) {
        lisp_put_text(&json, ",\"result\":");
    } else {
        lisp_put_text(&json, ",\"stage\":");
        json_string(&json, run->stage, (uint32_t)strlen(run->stage));
        if (run->line != 0) {
            lisp_put_text(&json, ",\"line\":");
            lisp_put_unsigned(&json, run->line, 10);
            lisp_put_text(&json, ",\"column\":");
            lisp_put_unsigned(&json, run->column, 10);
        }
        lisp_put_text(&json, ",\"error\":");
    }
    json_string(&json, value->text, value->length);
    lisp_put_text(&json, value->truncated ? ",\"truncated\":true}\n" : ",\"truncated\":false}\n");
    bool written = !json.truncated && FileWrite(report, (uint8_t *)bytes, json.length) == 0;
    free(bytes);
    return written;
}

static void batch_value(LispWorld *world, const LispSourceRun *run, bool ok, LispPreview *value)
{
    if (ok) {
        lisp_preview_value(world, run->result, true, value);
    } else if (condition_report.length != 0) {
        *value = condition_report;
    } else {
        const char *error =
            world->error == NULL ? "Lisp startup or evaluation failed" : world->error;
        uint32_t length = (uint32_t)strlen(error);
        value->truncated = length > sizeof(value->text);
        value->length = value->truncated ? sizeof(value->text) : length;
        memcpy(value->text, error, value->length);
    }
}

static bool set_program_argv(LispWorld *world, int32_t argc, char **argv)
{
    LispValue slots[3] = {LISP_NIL, LISP_NIL, LISP_NIL};
    uint32_t mark = lisp_root_mark(world);
    if (!lisp_root_push(world, slots, 3)) {
        return false;
    }
    lisp_store(world, &slots[0], lisp_intern(world, "*ARGV*", 6));
    while (argc > 0 && world->error == NULL) {
        const char *arg = argv[--argc];
        lisp_store(world, &slots[2], lisp_string(world, arg, (uint32_t)strlen(arg)));
        if (world->error == NULL) {
            lisp_store(world, &slots[1], lisp_cons(world, slots[2], slots[1]));
        }
    }
    if (world->error == NULL) {
        lisp_proclaim_special(world, slots[0], slots[1], true);
    }
    lisp_root_restore(world, mark);
    return world->error == NULL;
}

int lisp_run_program(LispWorld *world, int32_t argc, char **argv, LispLaunchMode mode)
{
    bool batch = mode == LISP_BATCH;
    const char *source = argv[0];
    const char *report = batch && argc == 2 ? argv[1] : NULL;
    char source_path[LISP_PATH_BYTES], report_path[LISP_PATH_BYTES];
    if (!lisp_workbench_path(source, source_path) ||
        (report != NULL && !lisp_workbench_path(report, report_path))) {
        cons32_puts("LISP: path is too long\n");
        return 1;
    }
    if (report != NULL && same_path(source_path, report_path)) {
        cons32_puts("LISP: batch report must use a different file from the source\n");
        return 1;
    }
    LispSourceRun run = {.stage = "startup"};
    bool ready = lisp_repl_source_world(world, 0, NULL, batch);
    if (ready) {
        lisp_condition_start(world);
        world->unhandled_condition = capture_condition;
        ready = set_program_argv(world, batch ? 1 : argc, argv);
    }
    bool ok = ready && (batch ? lisp_source_run(world, source, false, &run)
                              : lisp_program_eval(world, source, source_path, &run));
    if (ok && !batch) {
        return 0;
    }
    LispPreview value;
    batch_value(world, &run, ok, &value);
    if (ok) {
        Print("LISP: %u forms; result ", run.forms);
    } else if (run.line != 0) {
        Print("LISP: %s:%u:%u: ", source_path, run.line, run.column);
    } else if (!batch) {
        Print("LISP: %s: %s: ", source_path, run.stage);
    } else {
        cons32_puts("LISP: ");
    }
    lisp_preview_console(&value);
    cons32_putc('\n');
    if (report != NULL && !write_report(world, report, source_path, &run, ok, &value)) {
        Print("LISP: cannot write batch report %s\n", report);
        return 1;
    }
    return ok ? 0 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
