/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <kernel.h>

#include "execution.h"

static LispWorld world;
static volatile uint32_t peer_count;
static volatile bool peer_stop;
static LispProcess *native_process;
static uint32_t native_entries_run;

static void kernel_peer(void)
{
    while (!peer_stop) {
        peer_count++;
        TaskYield();
    }
}

static LispValue eval(const char *source)
{
    LispValue form = LISP_NIL;
    world.error = NULL;
    if (lisp_read(&world, source, &form)) {
        return lisp_eval(&world, form, LISP_NIL, 0);
    }
    return LISP_NIL;
}

static bool seed_definitions(void)
{
    world.loading_seed = true;
    eval("(defun descent (n) (if (= n 0) 1 (+ 1 (descent (- n 1)))))");
    bool ok = world.error == NULL;
    eval("(defparameter *worker* 9)");
    ok = ok && world.error == NULL;
    eval("(defun worker (n) (let ((*worker* n)) (%yield) (%sleep 50) *worker*))");
    ok = ok && world.error == NULL;
    eval("(defun failure () (let ((*worker* 99)) (%yield) (/ 1 0)))");
    world.loading_seed = false;
    return ok && world.error == NULL;
}

static bool deep_recursion(void)
{
    int32_t peer = TaskSpawnFn(kernel_peer, "LISP peer", TASK_INTERACTIVE, 0);
    if (peer < 0) {
        return false;
    }
    uint32_t before = peer_count;
    LispValue value = eval("(descent 120)");
    peer_stop = true;
    if (TaskWait(peer) != 0 || peer_count <= before) {
        return false;
    }
    LispProcess *repl = &world.execution->processes[0];
    return world.error == NULL && value == lisp_fixnum(121) && repl->max_frames > 120u &&
           repl->frame == NULL && repl->frames == 0 && world.root_count == 0;
}

static bool workers_are_isolated(void)
{
    LispValue value = eval("(let* ((a (%spawn #'worker 11)) (b (%spawn #'worker 22)))"
                           "  (list (%join b) (%join a) *worker*))");
    if (world.error != NULL) {
        return false;
    }
    LispValue expected[] = {lisp_fixnum(22), lisp_fixnum(11), lisp_fixnum(9)};
    for (uint32_t i = 0; i < sizeof(expected) / sizeof(expected[0]); i++) {
        LispValue item;
        if (!lisp_take(&world, &value, &item) || item != expected[i]) {
            return false;
        }
    }
    if (value != LISP_NIL || lisp_workers_pending(&world)) {
        return false;
    }
    eval("(%join (%spawn #'failure))");
    if (world.error == NULL || world.specials != LISP_NIL) {
        return false;
    }
    eval("(let ((a (list 'apply nil))) (rplaca (cdr a) a) (apply 'apply a))");
    return world.error != NULL && eval("*worker*") == lisp_fixnum(9) &&
           world.error == NULL && world.specials == LISP_NIL;
}

static uint32_t native_first(LispWorld *w, LispProcess *p, LispFrame *f)
{
    if (w != &world || p != native_process || f != p->frame ||
        f->continuation != 0 || lisp_native_read_slot(w, f, 4) != lisp_fixnum(77)) {
        return LISP_ERROR;
    }
    native_entries_run++;
    return lisp_native_call(w, p, f, 0, 1, 2, 3, 1);
}

static uint32_t native_second(LispWorld *w, LispProcess *p, LispFrame *f)
{
    if (w != &world || p != native_process || f != p->frame ||
        f->continuation != 1 || lisp_native_read_slot(w, f, 3) != lisp_fixnum(42) ||
        lisp_native_read_slot(w, f, 4) != lisp_fixnum(77)) {
        return LISP_ERROR;
    }
    native_entries_run++;
    return lisp_native_return(w, f, 3);
}

static bool native_dispatch(void)
{
    static const LispNativeEntry entries[] = {native_first, native_second};
    uint32_t id;
    if (!lisp_spawn_owned(&world, FRAME_EVAL, LISP_NIL, LISP_NIL, &id)) {
        return false;
    }
    native_process = lisp_find_process(&world, id);
    lisp_drop_frames(&world, native_process);
    LispFrame *frame = lisp_push_native(&world, native_process, LISP_NIL, entries, 2, 5);
    if (frame == NULL) {
        return false;
    }
    lisp_native_write_slot(&world, frame, 0, lisp_intern(&world, "+", 1));
    lisp_native_write_slot(&world, frame, 1, lisp_fixnum(20));
    lisp_native_write_slot(&world, frame, 2, lisp_fixnum(22));
    lisp_native_write_slot(&world, frame, 4, lisp_fixnum(77));
    while (native_process->state != LISP_DONE && lisp_run_ready(&world)) {
    }
    return native_process->state == LISP_DONE && native_process->error == NULL &&
           native_process->result == lisp_fixnum(42) && native_entries_run == 2;
}

static LispValue large_binding_form(void)
{
    LispValue bindings = LISP_NIL;
    for (uint32_t i = 0; i < 400u && world.error == NULL; i++) {
        LispValue name = lisp_gensym(&world, LISP_NIL);
        bindings = lisp_cons(&world, name, bindings);
    }
    LispValue body = lisp_cons(&world, lisp_fixnum(7), LISP_NIL);
    LispValue operands = lisp_cons(&world, bindings, body);
    return lisp_cons(&world, lisp_intern(&world, "LET", 3), operands);
}

static bool run_with_ready_peer(LispFrameKind kind, LispValue form, LispValue input,
                                LispValue expected)
{
    uint32_t first, second;
    if (world.error != NULL ||
        !lisp_spawn_owned(&world, kind, form, input, &first) ||
        !lisp_spawn_owned(&world, FRAME_EVAL, lisp_fixnum(42), LISP_NIL, &second)) {
        return false;
    }
    LispProcess *large = lisp_find_process(&world, first);
    LispProcess *peer = lisp_find_process(&world, second);
    uint32_t start = TimeMs();
    if (!lisp_run_ready(&world) || TimeMs() - start > 50u || large->state != LISP_READY ||
        !lisp_run_ready(&world) || peer->state != LISP_DONE || peer->result != lisp_fixnum(42)) {
        return false;
    }
    while (large->state != LISP_DONE) {
        start = TimeMs();
        if (!lisp_run_ready(&world) || TimeMs() - start > 50u) {
            return false;
        }
    }
    large->state = LISP_FREE;
    peer->state = LISP_FREE;
    return large->error == NULL && large->result == expected;
}

static bool large_bindings_yield(void)
{
    LispValue form = large_binding_form();
    if (!run_with_ready_peer(FRAME_EVAL, form, LISP_NIL, lisp_fixnum(7))) {
        return false;
    }
    LispValue function = eval("(lambda (&key k) k)");
    LispValue key = lisp_keyword(&world, "K", 1);
    LispValue keywords = LISP_NIL;
    for (uint32_t i = 300; i != 0 && world.error == NULL; i--) {
        LispValue value = lisp_cons(&world, lisp_fixnum((int32_t)i), keywords);
        keywords = lisp_cons(&world, key, value);
    }
    return run_with_ready_peer(FRAME_APPLY, function, keywords, lisp_fixnum(1));
}

static bool list_iteration_validation_yields(void)
{
    static const char scanner[] = "%CONTROL-DOLIST-LENGTH";
    LispValue function = lisp_intern(&world, scanner, sizeof(scanner) - 1u);
    LispValue list = LISP_NIL;
    for (uint32_t i = 0; i < 400u && world.error == NULL; i++) {
        list = lisp_cons(&world, LISP_NIL, list);
    }
    LispValue arguments = lisp_cons(&world, list, LISP_NIL);
    return run_with_ready_peer(FRAME_APPLY, function, arguments, lisp_fixnum(400));
}

static bool invalid_bindings_leave_values(void)
{
    eval("(let ((x (setq *worker* 20)) (x 2)) x)");
    if (world.error == NULL || eval("*worker*") != lisp_fixnum(9)) {
        return false;
    }
    eval("(setq *worker* 20 . malformed)");
    if (world.error == NULL || eval("*worker*") != lisp_fixnum(9)) {
        return false;
    }
    LispValue name = lisp_gensym(&world, LISP_NIL);
    LispValue bindings = lisp_cons(&world, name, LISP_NIL);
    lisp_pair(&world, bindings)[1] = bindings;
    LispValue args = lisp_cons(&world, bindings, LISP_NIL);
    LispValue form = lisp_cons(&world, lisp_intern(&world, "LET", 3), args);
    lisp_eval(&world, form, LISP_NIL, 0);
    return world.error != NULL;
}

int main(void)
{
    if (!lisp_init(&world) || !seed_definitions()) {
        return 1;
    }
    if (!deep_recursion()) {
        Print("Deep Lisp recursion or kernel peer: %s\n", world.error);
        return 2;
    }
    if (!workers_are_isolated()) {
        Print("Lisp workers: %s\n", world.error);
        return 3;
    }
    if (!native_dispatch()) {
        Print("Lisp native dispatch ran %u entries\n", native_entries_run);
        return 4;
    }
    if (!large_bindings_yield() || !invalid_bindings_leave_values()) {
        cons32_puts("Lisp binding validation did not preserve progress or values.\n");
        return 5;
    }
    if (eval("(cond (nil (/ 1 0)) ((+ 40 2)) (t (/ 1 0)))") != lisp_fixnum(42) ||
        eval("(cond (nil 1) (t 40 42) (t 0))") != lisp_fixnum(42)) {
        cons32_puts("Lisp COND did not retain the selected clause across continuations.\n");
        return 6;
    }
    if (!list_iteration_validation_yields()) {
        cons32_puts("DOLIST validation did not preserve peer progress.\n");
        return 7;
    }
    cons32_puts("Lisp logical frames, worker isolation and native dispatch passed.\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
