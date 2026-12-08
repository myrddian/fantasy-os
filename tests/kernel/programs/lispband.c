/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "band.h"
#include "execution.h"
#include "fixed.h"
#include "../lispband_module.h"

#include <cons32.h>
#include <kernel.h>
#include <stdlib.h>
#include <string.h>

static LispWorld world;

static LispValue read_form(const char *source)
{
    LispValue form = LISP_NIL;
    return lisp_read(&world, source, &form) ? form : LISP_NIL;
}

static LispValue eval(const char *source)
{
    LispValue form = read_form(source);
    return world.error == NULL ? lisp_eval(&world, form, LISP_NIL, 0) : LISP_NIL;
}

static bool damage_newer_slot(char mode)
{
    static const char path[] = "/SYS/LISP/WORLD.B";
    KFileStat stat;
    if (FileStat(path, &stat) != 0 || stat.size < BAND_HEADER + 32u + BAND_FOOTER) {
        return false;
    }
    BandBuffer bytes = {malloc(stat.size), stat.size, stat.size};
    if (bytes.bytes == NULL) {
        return false;
    }
    bool ok = FileRead(path, bytes.bytes, bytes.size) == (int32_t)bytes.size;
    if (ok && mode == 'R') {
        ok = lispband_damage_relocation(&bytes);
    } else if (ok) {
        /* Keep the envelope valid and make session-entry validation fail after graph allocation. */
        band_patch(&bytes, BAND_HEADER + 16u, MODULE_IMMEDIATE);
        band_patch(&bytes, BAND_HEADER + 20u, LISP_NIL);
    }
    if (ok) {
        band_patch(&bytes, bytes.size - BAND_FOOTER, band_crc(bytes.bytes, bytes.size - BAND_FOOTER));
        ok = FileWrite(path, bytes.bytes, bytes.size) == 0;
    }
    free(bytes.bytes);
    return ok;
}

static LispValue cell(uint32_t item)
{
    LispValue value = lisp_alloc(&world, LISP_CELL, 1);
    LispValue *fields = lisp_object(&world, value, LISP_CELL);
    if (fields != NULL) {
        lisp_store(&world, &fields[0], lisp_fixnum((int32_t)item));
    }
    return value;
}

static bool define_capture(const char *name, LispValue descriptor, LispValue capture)
{
    LispValue symbol = read_form(name);
    LispValue value = lisp_alloc(&world, LISP_CLOSURE, 3);
    LispValue *fields = lisp_object(&world, value, LISP_CLOSURE);
    if (fields == NULL || world.error != NULL) {
        return false;
    }
    lisp_store(&world, &fields[0], descriptor);
    fields[1] = 1;
    lisp_store(&world, &fields[2], capture);
    lisp_assign(&world, symbol, LISP_NIL, value);
    return true;
}

static bool seed_captures(void)
{
    if (lispband_install(&world, "((band-factory 0 1 0 1) (0 1 1 0 2 3 t 1))",
                         0, 2, BAND_FIXTURE_CAPTURE) == NULL) {
        return false;
    }
    LispValue factory = lisp_function(&world, read_form("BAND-FACTORY"));
    const LispValue *code = lisp_native_descriptor(&world, factory);
    const LispValue *templates = lisp_object(&world, code[LISP_CODE_TEMPLATES], LISP_VECTOR);
    LispValue descriptor = templates[1], shared = cell(19), distinct = cell(31);
    return world.error == NULL &&
           define_capture("*CAPTURE-A*", descriptor, shared) &&
           define_capture("*CAPTURE-B*", descriptor, shared) &&
           define_capture("*CAPTURE-C*", descriptor, distinct);
}

static bool verify_captures(void)
{
    const LispValue *a = lisp_object(&world, eval("*CAPTURE-A*"), LISP_CLOSURE);
    const LispValue *b = lisp_object(&world, eval("*CAPTURE-B*"), LISP_CLOSURE);
    const LispValue *c = lisp_object(&world, eval("*CAPTURE-C*"), LISP_CLOSURE);
    if (a == NULL || b == NULL || c == NULL || a == b || b == c || a == c ||
        a[0] != b[0] || b[0] != c[0] || a[2] != b[2] || b[2] == c[2] ||
        eval("(funcall *capture-a*)") != lisp_fixnum(19) ||
        eval("(funcall *capture-c*)") != lisp_fixnum(31)) {
        return false;
    }
    LispValue *shared = lisp_object(&world, a[2], LISP_CELL);
    lisp_store(&world, &shared[0], lisp_fixnum(21));
    return eval("(funcall *capture-b*)") == lisp_fixnum(21) &&
           eval("(funcall *capture-c*)") == lisp_fixnum(31);
}

static bool seed_literal(void)
{
    if (lispband_install(&world, "((band-literal 0 1 0 1))", 23, 1, BAND_FIXTURE_LITERAL) == NULL) {
        return false;
    }
    eval("(defparameter *band-literal* (band-literal))");
    eval("(rplacd *band-literal* *band-literal*)");
    return world.error == NULL;
}

static bool verify_literal(void)
{
    uint32_t raw;
    return eval("(eq (band-literal) *band-literal*)") == LISP_TRUE &&
           eval("(eq (cdr (band-literal)) *band-literal*)") == LISP_TRUE &&
           lisp_fixed_read(&world, eval("(car (band-literal))"), &raw) && raw == 23u << 16;
}

static bool refuses_live_state(void)
{
    LispValue function = lisp_function(&world, read_form("BAND-ENTRY"));
    uint32_t worker;
    if (world.error != NULL ||
        !lisp_spawn_owned(&world, FRAME_APPLY, function, LISP_NIL, &worker) ||
        lisp_band_save(&world, "BAND-ENTRY") || world.error == NULL ||
        strcmp(world.error, "storage-condition: save requires a quiescent Lisp world") != 0) {
        return false;
    }
    world.error = NULL;
    while (lisp_run_ready(&world)) {
    }
    LispValue name = read_form("*TRANSIENT-BODY*");
    LispValue body = lisp_lambda(&world, read_form("(nil 42)"), LISP_NIL);
    lisp_assign(&world, name, LISP_NIL, body);
    if (world.error != NULL || lisp_band_save(&world, "BAND-ENTRY") ||
        world.error == NULL ||
        strcmp(world.error, "storage-condition: world reaches an unsaveable object") != 0) {
        return false;
    }
    world.error = NULL;
    lisp_assign(&world, name, LISP_NIL, LISP_NIL);
    return FileSize("/SYS/LISP/WORLD.A") == KERR_NOT_FOUND;
}

static bool save(void)
{
    if (!lisp_init(&world)) {
        return false;
    }
    LispModule *original = lispband_install(&world, "((band-entry 0 1 0 1) (%cc-compile 1 1 1 2)"
                                                " (band-answer 2 1 0 1))", 42, 3, BAND_FIXTURE_STUB);
    if (original == NULL || !seed_captures() || !seed_literal()) {
        return false;
    }
    eval("(defparameter *left* (cons 42 nil))");
    eval("(rplacd *left* *left*)");
    eval("(defparameter *right* *left*)");
    eval("(defparameter *old-answer* #'band-answer)");
    eval("(defparameter *keep-hash* (make-hash-table :test 'eq))");
    eval("(%hash-set *left* *keep-hash* *right*)");
    eval("(defparameter *text* \"π\")");
    if (world.error != NULL || !refuses_live_state() || !lisp_band_save(&world, "BAND-ENTRY")) {
        return false;
    }
    LispModule *recent = lispband_install(&world, "((band-answer 0 1 0 1))", 73, 1, BAND_FIXTURE_STUB);
    if (recent == NULL || !lisp_band_save(&world, "BAND-ENTRY")) {
        return false;
    }
    Print("BAND cold code %u %u pair %u\n", original->code, recent->code, world.pair_base);
    return true;
}

static bool verify(char mode)
{
    uint32_t reserve = PagesTakeCode(64);
    LispValue entry;
    uint32_t expected = mode == 'F' ? 42u : 73u;
    if (reserve == 0 || lisp_band_resume(&world, 320, &entry) != BAND_WARM ||
        !lisp_named(&world, entry, "BAND-ENTRY") ||
        world.band_generation != (mode == 'F' ? 1u : 2u)) {
        return false;
    }
    if (eval("(eq *left* *right*)") != LISP_TRUE || eval("(eq (cdr *left*) *left*)") != LISP_TRUE ||
        eval("(eq (gethash *left* *keep-hash*) *right*)") != LISP_TRUE ||
        eval("(char-code (char *text* 0))") != lisp_fixnum(960) ||
        eval("(funcall *old-answer*)") != lisp_fixnum(42) ||
        eval("(band-answer)") != lisp_fixnum((int32_t)expected) ||
        !verify_captures() || !verify_literal()) {
        return false;
    }
    LispValue function = lisp_function(&world, read_form("BAND-ANSWER"));
    const LispValue *closure = lisp_object(&world, function, LISP_CLOSURE);
    const LispValue *code = lisp_object(&world, closure[0], LISP_NATIVE_CODE);
    const LispModule *native = (const LispModule *)code[LISP_CODE_MODULE];
    KMemInfo pool;
    if (MemInfo(&pool) != 0) {
        return false;
    }
    Print("BAND warm code %u pair %u pool %u\n", native->code, world.pair_base, pool.pool_pages_used);
    return world.error == NULL;
}

static bool reject_full_disk(void)
{
    LispValue entry;
    if (lisp_band_resume(&world, 320, &entry) != BAND_WARM || world.band_generation != 1 ||
        lispband_install(&world, "((band-answer 0 1 0 1))", 73, 1, BAND_FIXTURE_STUB) == NULL ||
        lisp_band_save(&world, "BAND-ENTRY") || world.error == NULL) {
        return false;
    }
    return strcmp(world.error, "file-error: band write or readback failed") == 0 &&
           world.band_generation == 1 && world.band_slot == 0 &&
           FileSize("/SYS/LISP/WORLD.B") == KERR_NOT_FOUND;
}

static bool cold_save(char mode)
{
    KMemInfo before, after;
    if (!lisp_init(&world) ||
        lispband_install(&world, "((band-entry 0 1 0 1) (%cc-compile 1 1 1 2))",
                         99, 2, BAND_FIXTURE_STUB) == NULL || MemInfo(&before) != 0) {
        return false;
    }
    uint32_t limit = __builtin_rdctx(10);
    uint32_t tuple[] = {world.pair_base, limit - 8u, limit};
    __builtin_pairset(tuple);
    bool saved = lisp_band_save(&world, "BAND-ENTRY");
    if (MemInfo(&after) != 0 || before.pool_pages_used != after.pool_pages_used ||
        before.code_pages_used != after.code_pages_used || __builtin_rdctx(8) != tuple[0] ||
        __builtin_rdctx(9) != tuple[1] || __builtin_rdctx(10) != tuple[2]) {
        return false;
    }
    if (mode == 'N') {
        return !saved && world.band_generation == 0 && world.error != NULL &&
               strcmp(world.error, "storage-condition: cannot verify a previous Lisp band") == 0;
    }
    return saved && world.band_generation == (mode == 'C' ? 2u : 3u) &&
           world.band_slot == (mode == 'C' ? 1u : 0u);
}

static bool run(char mode)
{
    switch (mode) {
    case 'C':
    case 'D':
    case 'N':
        return cold_save(mode);
    case 'V':
    case 'F':
        return verify(mode);
    case 'X':
    case 'R':
        return damage_newer_slot(mode);
    case 'W':
        return reject_full_disk();
    default:
        return save();
    }
}

int main(void)
{
    uint8_t mode = 'S';
    FileRead("/BANDMODE.TXT", &mode, 1);
    bool ok = run((char)mode);
    if (ok) {
        cons32_puts("BAND fixture passed.\n");
    } else {
        Print("BAND fixture failed: %s\n", world.error == NULL ? "check" : world.error);
    }
    for (;;) {
        TaskSleep(1000);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
