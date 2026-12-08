/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <kernel.h>
#include <string.h>

#include "lisp.h"

static LispWorld world;

static bool create_pressure(KMemInfo *state, uint32_t *runs, uint32_t *count)
{
    while (state->pool_largest_free_run > 16u && *count < 32u) {
        uint32_t base = PagesTake(state->pool_largest_free_run - 16u);
        if (base == 0) {
            Print("pressure could not take %u pages\n", state->pool_largest_free_run - 16u);
            return false;
        }
        runs[(*count)++] = base;
        if (MemInfo(state) != 0) {
            return false;
        }
    }
    if (state->pool_largest_free_run != 16u) {
        Print("pressure leaves largest run %u after %u allocations\n",
              state->pool_largest_free_run, *count);
        return false;
    }
    return true;
}

static bool partial_arenas_return(void)
{
    KMemInfo original, held, failed, restored;
    uint32_t runs[32], count = 0;
    if (MemInfo(&original) != 0 || original.pool_largest_free_run <= 16u) {
        return false;
    }
    held = original;
    bool ok = create_pressure(&held, runs, &count);
    if (ok) {
        bool initialized = lisp_init_with_pages(&world, 16);
        ok = MemInfo(&failed) == 0 && !initialized && world.pair_base == 0 &&
             world.object_base == 0 && held.pool_pages_used == failed.pool_pages_used &&
             held.pool_largest_free_run == failed.pool_largest_free_run;
        if (!ok) {
            Print("pressure init=%u pair=%x obj=%x before=%u after=%u\n", (uint32_t)initialized,
                  world.pair_base, world.object_base, held.pool_pages_used, failed.pool_pages_used);
        }
    }
    while (count != 0) {
        PagesGive(runs[--count]);
    }
    bool fits = MemInfo(&restored) == 0 && restored.pool_pages_used == original.pool_pages_used &&
                restored.pool_largest_free_run == original.pool_largest_free_run;
    if (!fits) {
        Print("pressure restore initial=%u after=%u largest=%u/%u\n",
              original.pool_pages_used, restored.pool_pages_used,
              original.pool_largest_free_run, restored.pool_largest_free_run);
    }
    return ok && fits;
}

static bool tags_match(void)
{
    LispValue pair = lisp_cons(&world, LISP_TRUE, LISP_NIL);
    LispValue string = lisp_string(&world, "x", 1);
    const uint32_t *header = (const uint32_t *)(string - 2u);
    return LISP_NIL == 0x03u && LISP_TRUE == 0x07u && LISP_UNBOUND == 0x0bu &&
           LISP_EOF == 0x13u && lisp_char(65) == 0x104fu &&
           lisp_fixnum(-1) == 0xfffffffcu && lisp_fixnum(LISP_FIX_MIN) == 0x80000000u &&
           pair == world.pair_base + 1u && string == world.object_base + 2u &&
           header[0] == 0x402u && header[1] == 0 && header[2] == 1 && header[3] == 'x' &&
           lisp_pair(&world, pair + 8u) == NULL &&
           lisp_object(&world, string, LISP_SYMBOL) == NULL &&
           lisp_object(&world, string + 8u, LISP_STRING) == NULL;
}

static LispValue evaluate(const char *source)
{
    LispValue form;
    world.error = NULL;
    return lisp_read(&world, source, &form) ? lisp_eval(&world, form, LISP_NIL, 0) : LISP_NIL;
}

static bool roots_restore(void)
{
    LispValue outer = LISP_TRUE;
    if (!lisp_root_push(&world, &outer, 1)) {
        return false;
    }
    if (evaluate("(let* ((x 9) (y (1+ x))) (funcall (lambda (z) (+ z y)) 8))") !=
            lisp_fixnum(18) || world.error != NULL || lisp_root_mark(&world) != 1u) {
        return false;
    }
    evaluate("(let ((x 64)) (funcall (lambda (z) (/ z 0)) x))");
    if (world.error == NULL || lisp_root_mark(&world) != 1u ||
        world.roots[0].slots[0] != LISP_TRUE || world.specials != LISP_NIL) {
        return false;
    }
    lisp_root_restore(&world, 0);
    return lisp_root_mark(&world) == 0;
}

static bool definitions_publish_after_validation(void)
{
    world.loading_seed = true;
    evaluate("(defun checked (x) (+ x 1))");
    if (world.error != NULL) {
        return false;
    }
    evaluate("(defun checked (x x) (+ x 2))");
    bool rejected = world.error != NULL;
    world.loading_seed = false;
    return rejected && evaluate("(checked 41)") == lisp_fixnum(42) && world.error == NULL;
}

static bool arguments_survive_defaults(void)
{
    LispValue value = evaluate(
        "(let* ((a (list :k 4))"
        "       (f (lambda (&key (x (progn (rplacd (cdr a) a) 0)) y k) k)))"
        "  (apply f a))");
    if (value != lisp_fixnum(4) || world.error != NULL || lisp_root_mark(&world) != 0) {
        return false;
    }
    value = evaluate(
        "(let* ((a (list :k 4))"
        "       (f (lambda (&rest keys &key (x (progn (rplacd (cdr keys) keys) 0)) k) k)))"
        "  (apply f a))");
    if (value != lisp_fixnum(4) || world.error != NULL || lisp_root_mark(&world) != 0) {
        return false;
    }
    evaluate("((lambda (&optional (x 7 nil)) x))");
    if (world.error == NULL || lisp_root_mark(&world) != 0) {
        return false;
    }
    evaluate("(funcall (function (invalid . checked)) 38)");
    return world.error != NULL && lisp_root_mark(&world) == 0;
}

static bool declarations_are_scoped(void)
{
    world.loading_seed = true;
    evaluate("(defun seed-declared () (declare (special dyn)) dyn)");
    world.loading_seed = false;
    if (world.error != NULL) {
        return false;
    }
    LispValue value = evaluate(
        "((lambda (dyn &optional (y (seed-declared)))"
        "   (declare (special dyn))"
        "   (+ y (let ((dyn 1)) (+ dyn (seed-declared))))) 20)");
    if (world.error != NULL || value != lisp_fixnum(41) || world.specials != LISP_NIL) {
        return false;
    }
    value = evaluate("(let* ((dyn 20) (y (seed-declared)))"
                     "  (declare (special dyn)) (+ dyn y 2))");
    if (world.error != NULL || value != lisp_fixnum(42) || world.specials != LISP_NIL) {
        return false;
    }
    evaluate("(seed-declared)");
    return world.error != NULL && world.specials == LISP_NIL;
}

static bool utf8_reader_checks_raw_scalars(void)
{
    static const char comment[] = {'4', '2', ' ', ';', (char)0xc0u, (char)0xafu, 0};
    static const char escaped[] = {'"', (char)0xc3u, 92, (char)0xa9u, '"', 0};
    static const char valid[] = {'4', '2', ' ', ';', (char)0xc3u, (char)0xa9u, 0};
    evaluate(comment);
    if (world.error == NULL) {
        return false;
    }
    evaluate(escaped);
    return world.error != NULL && evaluate(valid) == lisp_fixnum(42) && world.error == NULL;
}

static bool symbols_publish_atomically(void)
{
    uint32_t before = world.words_used;
    LispValue buckets[LISP_INTERN_BUCKETS];
    memcpy(buckets, world.interned, sizeof(buckets));
    while (lisp_reserve(&world, 1, 0)) {
        lisp_cons(&world, LISP_NIL, LISP_NIL);
    }
    world.error = NULL;
    LispValue symbol = lisp_intern(&world, "SHOULD-NOT-INTERN", 17);
    return symbol == LISP_NIL && world.error != NULL && world.words_used == before &&
           memcmp(buckets, world.interned, sizeof(buckets)) == 0;
}

int main(void)
{
    /* Let the launcher return the staging run for this ELF before sampling the pool. */
    TaskSleep(10);
    if (!partial_arenas_return()) {
        return 1;
    }
    if (!lisp_init_with_pages(&world, 4) || !tags_match()) {
        return 2;
    }
    if (!roots_restore()) {
        return 3;
    }
    if (!definitions_publish_after_validation()) {
        return 4;
    }
    if (!arguments_survive_defaults() || !declarations_are_scoped() ||
        !utf8_reader_checks_raw_scalars() || !symbols_publish_atomically()) {
        return 5;
    }
    cons32_puts("Lisp seed tags, roots and failed allocations passed.\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
