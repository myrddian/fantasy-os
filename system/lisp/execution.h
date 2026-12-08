/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LISP_EXECUTION_H
#define CONS32_LISP_EXECUTION_H

#include "lisp.h"

#define LISP_PROCESS_LIMIT 8u
#define LISP_FRAME_LIMIT 1024u
#define LISP_FRAME_INLINE 12u
#define LISP_NATIVE_SLOTS 288u
#define LISP_NO_PROCESS LISP_PROCESS_LIMIT
#define LISP_NO_SLOT 0xffffffffu

typedef enum LispAction {
    LISP_NEXT, LISP_CALL, LISP_RETURN, LISP_YIELD, LISP_UNWIND, LISP_ERROR
} LispAction;

typedef uint32_t (*LispNativeEntry)(LispWorld *, LispProcess *, LispFrame *);

enum LispInputSlot {
    INPUT_NAME, INPUT_INIT, INPUT_SUPPLIED, INPUT_VALUE, INPUT_WORDS
};

#define LISP_INPUT_BASE 8u

typedef enum LispBodyPhase {
    BODY_SCAN, BODY_FORMALS, BODY_KEYWORD, BODY_KEY_MATCH, BODY_BIND, BODY_DEFAULT
} LispBodyPhase;

typedef enum LispFrameKind {
    FRAME_EVAL, FRAME_IF, FRAME_SEQUENCE, FRAME_CALL, FRAME_APPLY, FRAME_BODY,
    FRAME_LET, FRAME_SETQ, FRAME_SPECIAL, FRAME_LOOP, FRAME_BOOLEAN, FRAME_WHEN, FRAME_COND,
    FRAME_QUOTE, FRAME_MACROEXPAND, FRAME_SPLICE, FRAME_NATIVE, FRAME_MULTIPLE_LIST,
    FRAME_NATIVE_BIND, FRAME_DEFINE, FRAME_TRANSFER_CLEANUP,
    FRAME_CONDITION_SCOPE, FRAME_CONDITION_SIGNAL, FRAME_CONSOLE_READ,
#ifdef LISP_DEVICE_BRIDGE
    FRAME_DEVICE_CALL
#endif
} LispFrameKind;

struct LispFrame {
    LispFrame *caller, *gc_next, *transfer_target;
    LispFrame *control_cursor, *signal_scope, *handler_scope;
    LispValue closure, specials, value, values;
    LispValue cleanup, cleanup_environment, scope;
    const char *transfer_error;
    const char *signal_message;
    uint32_t transfer_mode;
    uint32_t continuation, return_slot, slot_count, values_slot;
    LispValue *slots;
    const LispNativeEntry *entries;
    uint32_t entry_count;
    uint32_t call_function, first_argument, argument_count, result_slot;
    bool call_pending;
    LispFrameKind kind;
    uint32_t phase, index, limit, mode;
    bool restores_specials, gc_live, cleanup_is_call;
    uint32_t *binding_names;
    uint32_t binding_capacity, binding_probe;
    LispValue local[LISP_FRAME_INLINE];
};

typedef enum LispProcessState {
    LISP_FREE, LISP_READY, LISP_RUNNING, LISP_WAIT_JOIN, LISP_WAIT_TIME, LISP_WAIT_DEBUG,
    LISP_WAIT_CONSOLE, LISP_DONE, LISP_WAIT_EVENT
#if __CONS32_PROFILE__ && defined(LISP_DEVICE_BRIDGE)
    , LISP_WAIT_EDGE, LISP_WAIT_SOUND
#endif
} LispProcessState;

struct LispProcess {
    LispFrame *frame, *transfer_target;
    LispValue specials, result, values;
    LispValue transfer_primary, transfer_values;
    const char *transfer_error;
    uint32_t transfer_mode;
    const char *error;
    uint32_t id, frames, max_frames, wake, join_id;
    LispProcessState state;
    bool yield;
};

struct LispExecution {
    LispProcess processes[LISP_PROCESS_LIMIT];
    LispFrame *free_frames, *gc_frames;
    uint32_t ready[LISP_PROCESS_LIMIT];
    uint32_t first, count, next_id, active;
    /* Set when a quantum leaves a process waiting; lisp_wake_waiters clears it. */
    bool waiting;
};

LispFrame *lisp_push_frame(LispWorld *, LispProcess *, LispFrameKind, uint32_t);
LispFrame *lisp_push_form(LispWorld *, LispProcess *, LispFrameKind, LispValue, LispValue);
LispFrame *lisp_push_apply(LispWorld *, LispProcess *, LispValue, LispValue);
LispFrame *lisp_push_eval(LispWorld *, LispProcess *, LispValue, LispValue);
void lisp_frame_begin(LispWorld *, LispFrame *, LispFrameKind, LispValue, LispValue);
void lisp_return_frame(LispWorld *, LispProcess *, LispValue);
void lisp_return_values(LispWorld *, LispProcess *, LispValue, LispValue);
LispValue lisp_values_list(LispWorld *, LispValue, LispValue);
void lisp_multiple_list_step(LispWorld *, LispProcess *, LispFrame *);
void lisp_drop_frames(LispWorld *, LispProcess *);

bool lisp_execution_init(LispWorld *);
bool lisp_run_ready(LispWorld *);
bool lisp_workers_pending(const LispWorld *);
LispValue lisp_wait_eval(LispWorld *);
void lisp_queue_top(LispWorld *);
void lisp_enqueue(LispExecution *, uint32_t);
void lisp_wake_waiters(LispWorld *);
void lisp_dispatch_frame(LispWorld *, LispProcess *, LispFrame *);
void lisp_eval_step(LispWorld *, LispProcess *, LispFrame *);
bool lisp_next_form(LispWorld *, LispFrame *, LispValue *, const char *);
void lisp_start_list_scan(LispWorld *, LispFrame *, LispValue);
bool lisp_list_scan_step(LispWorld *, LispFrame *, const char *);
void lisp_flow_step(LispWorld *, LispProcess *, LispFrame *);
bool lisp_unpack_binding(LispWorld *, LispValue, LispValue *, LispValue *);
bool lisp_append_binding(LispWorld *, LispValue *, LispValue *, LispValue, LispValue);
bool lisp_prepare_binding_names(LispWorld *, LispFrame *);
bool lisp_clear_binding_names(LispFrame *);
void lisp_begin_binding_probe(LispFrame *, LispValue);
bool lisp_probe_binding_name(LispWorld *, LispFrame *, LispValue);
void lisp_release_binding_names(LispFrame *);
void lisp_binding_step(LispWorld *, LispProcess *, LispFrame *);
void lisp_loop_step(LispWorld *, LispProcess *, LispFrame *);
/* FRAME_LOOP mode bits. A stand-in runs a REPL loop in place of its compiled form (eval.c) and
 * reports what the compiled loop reports: its count error and every value of its result form. */
#define LISP_LOOP_COUNTED 1u
#define LISP_LOOP_STAND_IN 2u
LispValue lisp_native_dolist_next(LispWorld *, LispFrame *, uint32_t, uint32_t, uint32_t);
void lisp_begin_splice(LispWorld *, LispFrame *);
void lisp_splice_step(LispWorld *, LispFrame *);
void lisp_call_step(LispWorld *, LispProcess *, LispFrame *);
void lisp_quote_step(LispWorld *, LispProcess *, LispFrame *);
bool lisp_apply_builtin(LispWorld *, LispProcess *, LispFrame *);
void lisp_begin_arguments(LispWorld *, LispFrame *, LispValue, LispValue);
void lisp_argument_plan_step(LispWorld *, LispFrame *);
void lisp_native_bind_step(LispWorld *, LispProcess *, LispFrame *);
void lisp_native_define_step(LispWorld *, LispProcess *, LispFrame *);
bool lisp_native_definitions(LispWorld *);
void lisp_native_lambda(LispWorld *, LispFrame *, LispValue);
void lisp_native_form(LispWorld *, LispFrame *, LispValue);
void lisp_native_step(LispWorld *, LispProcess *, LispFrame *);
bool lisp_native_enter_slots(LispWorld *, LispProcess *, LispFrame *);
void lisp_process_call(LispWorld *, LispProcess *, LispFrame *);
bool lisp_is_process_call(LispWorld *, LispValue);
bool lisp_spawn_owned(LispWorld *, LispFrameKind, LispValue, LispValue, uint32_t *);
LispProcess *lisp_find_process(LispWorld *, uint32_t);

LispFrame *lisp_push_native(LispWorld *, LispProcess *, LispValue,
                            const LispNativeEntry *, uint32_t entries, uint32_t slots);
LispValue lisp_native_read_slot(LispWorld *, const LispFrame *, uint32_t);
void lisp_native_write_slot(LispWorld *, LispFrame *, uint32_t, LispValue);
uint32_t lisp_native_next(LispWorld *, LispFrame *, uint32_t);
uint32_t lisp_native_call(LispWorld *, LispProcess *, LispFrame *, uint32_t function,
                          uint32_t argument, uint32_t count, uint32_t result, uint32_t resume);
uint32_t lisp_native_return(LispWorld *, LispFrame *, uint32_t);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
