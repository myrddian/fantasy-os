/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gen.h"

#include "diag.h"

#include <string.h>

/* The startup code at address 0, or an object's __cc_entry, and the three routines that
 * compiler/runtime/start.c declares but only the code generator can supply
 * (spec/abi/c-calling-v1.md#startup):
 *   __cc_toplevel  calls each HolyC32 file's top-level routine in command-line order, so it is
 *                  empty for C. A program that defines __cc_toplevel itself replaces it.
 *   __cc_main      calls main with zero arguments and leaves its result, or 0 without main.
 *   __cc_halt      halts the machine with its argument as TOS.
 */

static const char *const hook_names[] = { "__cc_toplevel", "__cc_main", "__cc_halt" };

#define HOOK_COUNT 3

int gen_is_hook(const char *name)
{
    int i;

    for (i = 0; name != NULL && i < HOOK_COUNT; i++) {
        if (strcmp(name, hook_names[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

static Obj *find_function(Program *p, const char *name)
{
    Obj *obj;

    for (obj = p->objects; obj != NULL; obj = obj->next) {
        if (obj->is_function && obj->linkage == LINK_EXTERNAL && obj->name != NULL &&
            strcmp(obj->name, name) == 0) {
            return obj;
        }
    }
    return NULL;
}

/* CALL _start, then HALT with its result as TOS. Without a runtime start file the program
 * halts with 0, except that -nostart requires the program's own _start. */
void gen_startup(Gen *g)
{
    Obj *start = find_function(g->prog, "_start");

    if (g->no_start && (start == NULL || !start->is_defined)) {
        diag_error(NULL, 0, 0, "-nostart needs a definition of _start");
        return;
    }
    if (start == NULL || !start->is_defined) {
        gen_imm(g, OP_LIT, 0);
    } else {
        gen_jump(g, OP_CALL, gen_obj_ref(g, start));
    }
    gen_op(g, OP_HALT);
}

void gen_debug_enter(Gen *g, uint32_t bytes)
{
    if (g->keep_frames) {
        gen_imm(g, OP_ENTER, bytes);
    }
}

void gen_debug_exit(Gen *g, Op terminal)
{
    if (g->keep_frames) {
        gen_op(g, OP_LEAVE);
    }
    gen_op(g, terminal);
}

static void gen_main_hook(Gen *g)
{
    Obj *main_fn = find_function(g->prog, "main");
    int i;

    if (main_fn == NULL || !main_fn->is_defined) {
        gen_imm(g, OP_LIT, 0);
        gen_debug_exit(g, OP_RET);
        return;
    }
    for (i = 0; i < main_fn->type->param_count; i++) {
        gen_imm(g, OP_LIT, 0); /* argc 0, argv NULL */
    }
    gen_jump(g, OP_CALL, gen_obj_ref(g, main_fn));
    if (main_fn->type->base->kind == TY_VOID) {
        gen_imm(g, OP_LIT, 0);
    }
    gen_debug_exit(g, OP_RET);
}

static void gen_hook(Gen *g, Obj *obj)
{
    gen_label(g, gen_obj_ref(g, obj));
    gen_debug_enter(g, 0);
    if (strcmp(obj->name, "__cc_toplevel") == 0) {
        gen_toplevel_calls(g);
        gen_debug_exit(g, OP_RET);
    } else if (strcmp(obj->name, "__cc_main") == 0) {
        gen_main_hook(g);
    } else {
        gen_debug_exit(g, OP_HALT); /* the argument is already TOS */
    }
}

/* A function that the entry calls and another object supplies, such as the kernel export
 * TaskArgv, which the inputs may also declare: the same symbol either way. */
static int entry_import_ref(Gen *g, const char *name)
{
    Obj *declared = find_function(g->prog, name);
    int id;

    if (declared != NULL) {
        return gen_obj_ref(g, declared);
    }
    id = image_new_id(g->im);
    image_set_name(g->im, id, name);
    return id;
}

/* An object's main(argc, argv) gets them from the kernel (spec/abi/elf-v1.md#entry), with argc
 * in a frame slot of its own:
 *     ENTER 4; LEAL -4; CALL TaskArgv; LDL -4; SWAP; CALL main; LEAVE; RET */
static void gen_entry_main_args(Gen *g, Obj *main_fn)
{
    if (!g->keep_frames) {
        gen_imm(g, OP_ENTER, 4);
    }
    gen_imm(g, OP_LEAL, (uint32_t)-4);
    gen_jump(g, OP_CALL, entry_import_ref(g, "TaskArgv"));
    gen_imm(g, OP_LDL, (uint32_t)-4);
    gen_op(g, OP_SWAP);
    gen_jump(g, OP_CALL, gen_obj_ref(g, main_fn));
    if (main_fn->type->base->kind == TY_VOID) {
        gen_imm(g, OP_LIT, 0);
    }
    gen_op(g, OP_LEAVE);
    gen_op(g, OP_RET);
}

/* A program object defines main or has top-level statements. Any other object is a library
 * object and has no entry (spec/abi/elf-v1.md#program-and-library-objects). */
static int is_program(Gen *g)
{
    Obj *main_fn = find_function(g->prog, "main");
    int i;

    for (i = 0; i < g->prog->unit_count; i++) {
        if (g->prog->units[i].toplevel != NULL) {
            return 1;
        }
    }
    return main_fn != NULL && main_fn->is_defined;
}

/* Starts the global __cc_entry at the current position. */
static void gen_entry_label(Gen *g)
{
    int id = image_new_id(g->im);

    image_set_name(g->im, id, "__cc_entry");
    gen_label(g, id);
}

/* The entry of a program object (spec/abi/elf-v1.md#entry): the C library's start-up
 * __cc_libc_init, the top-level statements in file order, then main, returning its result or 0.
 * A main of two parameters gets argc and argv from TaskArgv. The loader does the setup of start.c.
 * With -nostart the object that defines _start is the program object, and its entry is
 * CALL _start; HALT, as at address 0 of an image. */
void gen_entry(Gen *g)
{
    Obj *main_fn = find_function(g->prog, "main");
    Obj *start = find_function(g->prog, "_start");
    int args = main_fn != NULL && main_fn->is_defined && main_fn->type->param_count == 2;

    if (g->no_start) {
        if (start != NULL && start->is_defined) {
            gen_entry_label(g);
            gen_debug_enter(g, 0);
            gen_jump(g, OP_CALL, gen_obj_ref(g, start));
            gen_debug_exit(g, OP_HALT);
        }
        return;
    }
    if (!is_program(g)) {
        return;
    }
    gen_entry_label(g);
    gen_debug_enter(g, args ? 4 : 0);
    gen_jump(g, OP_CALL, entry_import_ref(g, "__cc_libc_init"));
    gen_toplevel_calls(g);
    if (args) {
        gen_entry_main_args(g, main_fn);
    } else {
        gen_main_hook(g);
    }
}

void gen_hooks(Gen *g)
{
    Obj *obj;

    for (obj = g->prog->objects; obj != NULL; obj = obj->next) {
        if (obj->is_function && !obj->is_defined && obj->is_used && gen_is_hook(obj->name)) {
            gen_hook(g, obj);
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
