/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LISP_H
#define CONS32_LISP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <lisp_device_config.h>

/* An embedded application can service its devices during long Lisp operations. */
#ifdef LISP_APPLICATION_POLL
#define LISP_POLL_EVERY(index, mask) \
    do { \
        if (((index) & (mask)) == 0) { \
            LISP_APPLICATION_POLL(); \
        } \
    } while (0)
#else
#define LISP_APPLICATION_POLL() ((void)0)
#define LISP_POLL_EVERY(index, mask) ((void)0)
#endif

typedef uint32_t LispValue;
typedef struct LispFrame LispFrame;
typedef struct LispProcess LispProcess;
typedef struct LispExecution LispExecution;
typedef struct LispHeap LispHeap;
typedef struct LispModule LispModule;
typedef struct LispSourceLocation LispSourceLocation;
#ifdef LISP_DEVICE_BRIDGE
typedef struct LispDevices LispDevices;
#endif

#define LISP_NIL 3u
#define LISP_TRUE 7u
#define LISP_UNBOUND 11u
#define LISP_EOF 19u
#define LISP_FIX_MIN (-536870912)
#define LISP_FIX_MAX 536870911
#define LISP_DEPTH 48u
#define LISP_LINE 256u
#define LISP_OBJECT_PAGES 32u
#define LISP_INTERN_BUCKETS 64u
#define LISP_ROOT_SPANS 256u

enum LispKind {
    LISP_SYMBOL = 1,
    LISP_STRING = 2,
    LISP_VECTOR = 3,
    LISP_BYTES = 4,
    LISP_CLOSURE = 5,
    LISP_CELL = 6,
    LISP_STRUCT_DESCRIPTOR = 7,
    LISP_STRUCT = 8,
    LISP_HASH = 9,
    LISP_FIXED = 10,
    LISP_NATIVE_CODE = 11,
    LISP_CONDITION = 12,
    LISP_INTERPRETED_BODY = 16,
    LISP_BUILTIN = 17,
    LISP_METHOD_BODY = 18,
#ifdef LISP_DEVICE_BRIDGE
    LISP_DEVICE_HANDLE = 19
#endif
};

enum LispSymbolField {
    LISP_SYM_NAME,
    LISP_SYM_PACKAGE,
    LISP_SYM_VALUE,
    LISP_SYM_FUNCTION,
    LISP_SYM_MACRO,
    LISP_SYM_PROPERTIES,
    LISP_SYM_FLAGS,
    LISP_SYM_FIELDS
};

#define LISP_USER_PACKAGE 1u
#define LISP_KEYWORD_PACKAGE 2u
#define LISP_SPECIAL 1u

typedef struct LispRootSpan {
    LispValue *slots;
    uint32_t count;
} LispRootSpan;

typedef struct LispWorld {
    uint32_t pair_base, pairs_used;
    uint32_t object_base, words_used;
    LispHeap *heap;
    LispModule *retired_modules;
    LispValue interned[LISP_INTERN_BUCKETS];
    LispValue specials, dispatch_specials, emergency_condition;
    void (*debugger)(struct LispWorld *, LispProcess *);
    void (*resume_trap)(struct LispWorld *);
    void (*definition_published)(struct LispWorld *, LispValue);
    void (*unhandled_condition)(struct LispWorld *, LispValue);
    const LispSourceLocation *source_location;
    LispExecution *execution;
#ifdef LISP_DEVICE_BRIDGE
    LispDevices *devices;
#endif
    LispRootSpan roots[LISP_ROOT_SPANS];
    uint32_t root_count, gensym;
    uint32_t band_generation, band_slot;
    bool loading_seed, cold_compiling, debugger_aborted;
    const char *error;
} LispWorld;

bool lisp_init(LispWorld *world);
bool lisp_init_with_pages(LispWorld *, uint32_t pair_pages);
void lisp_store(LispWorld *, LispValue *, LispValue);
void lisp_gc_shade(LispWorld *, LispValue);
void lisp_gc_start(LispWorld *);
bool lisp_gc_slice(LispWorld *);
void lisp_gc_poll(LispWorld *);
void lisp_gc_safe_point(LispWorld *);
bool lisp_gc_pending(const LispWorld *);
LispValue lisp_error(LispWorld *world, const char *message);
uint32_t lisp_root_mark(const LispWorld *world);
bool lisp_root_push(LispWorld *world, LispValue *slots, uint32_t count);
void lisp_root_restore(LispWorld *world, uint32_t mark);
LispValue lisp_fixnum(int32_t number);
int32_t lisp_number(LispValue value);
bool lisp_is_char(LispValue value);
LispValue lisp_char(uint32_t scalar);
bool lisp_scalar_valid(uint32_t scalar);
uint32_t lisp_utf8_decode(const char *bytes, uint32_t available, uint32_t *scalar);
uint32_t lisp_utf8_encode(uint32_t scalar, char *bytes);
bool lisp_utf8_string(const LispValue *string, char *out, uint32_t cap, uint32_t *count);
int32_t lisp_console_cell(uint32_t scalar);
void lisp_echo_scalar(uint32_t scalar);
bool lisp_reserve(LispWorld *world, uint32_t pairs, uint32_t words);
bool lisp_pair_available(const LispWorld *);
LispValue lisp_cons(LispWorld *world, LispValue car, LispValue cdr);
LispValue *lisp_pair(LispWorld *world, LispValue value);
bool lisp_take(LispWorld *world, LispValue *list, LispValue *value);
bool lisp_list_length(LispWorld *world, LispValue list, uint32_t *length);
LispValue lisp_alloc(LispWorld *world, uint32_t kind, uint32_t payload_words);
LispValue *lisp_object(LispWorld *world, LispValue value, uint32_t kind);
LispValue lisp_string(LispWorld *world, const char *bytes, uint32_t length);
LispValue lisp_intern(LispWorld *world, const char *name, uint32_t length);
LispValue lisp_gensym(LispWorld *world, LispValue prefix);
LispValue lisp_keyword(LispWorld *world, const char *name, uint32_t length);
bool lisp_named(LispWorld *world, LispValue value, const char *name);
LispValue lisp_join_name(LispWorld *, const char *, LispValue);
bool lisp_same_name(LispWorld *world, LispValue left, LispValue right);
bool lisp_bindable(LispWorld *world, LispValue name);

bool lisp_read(LispWorld *world, const char *source, LispValue *value);
bool lisp_read_next(LispWorld *world, const char **source, LispValue *value);
bool lisp_load_source(LispWorld *world, const char *path);
bool lisp_eval_source(LispWorld *world, const char *path);
void lisp_print(LispWorld *world, LispValue value);
LispValue lisp_eval(LispWorld *world, LispValue form, LispValue environment, uint32_t depth);
LispValue lisp_lambda(LispWorld *world, LispValue forms, LispValue environment);
LispValue lisp_intrinsic_macro(LispWorld *, LispValue);
LispValue lisp_function(LispWorld *world, LispValue name);
bool lisp_builtin_named(LispWorld *world, LispValue name);
bool lisp_syntax_named(LispWorld *world, LispValue name);
LispValue lisp_define(LispWorld *world, LispValue forms, LispValue environment, bool macro);
LispValue lisp_lookup(LispWorld *world, LispValue symbol, LispValue environment);
void lisp_assign(LispWorld *world, LispValue name, LispValue environment, LispValue value);
void lisp_publish_function(LispWorld *, LispValue, LispValue, bool);
bool lisp_special_unbound(LispWorld *, LispValue);
void lisp_proclaim_special(LispWorld *, LispValue, LispValue, bool);
bool lisp_proclaimed_special(LispWorld *, LispValue);
bool lisp_bind_dynamic(LispWorld *, LispValue, LispValue);
LispValue lisp_lookup_dynamic(LispWorld *, LispValue);
void lisp_assign_dynamic(LispWorld *, LispValue, LispValue);
bool lisp_declared_special(LispWorld *, LispValue, LispValue);
bool lisp_special_declarations(LispWorld *, LispValue *, LispValue *);
bool lisp_mark_special_reference(LispWorld *, LispValue, LispValue *);
bool lisp_mark_special_references(LispWorld *, LispValue, LispValue *);
bool lisp_bind_in_scope(LispWorld *, LispValue, LispValue, LispValue, LispValue *);
bool lisp_bind(LispWorld *world, LispValue name, LispValue value, LispValue *environment);
bool lisp_parameters_valid(LispWorld *world, LispValue params);
LispValue lisp_arithmetic(LispWorld *world, char operation, LispValue arguments);
LispValue lisp_integer_op(LispWorld *world, const char *name, LispValue arguments);
LispValue lisp_list_op(LispWorld *world, const char *name, LispValue arguments);
LispValue lisp_sequence_op(LispWorld *world, const char *name, LispValue arguments);
LispValue lisp_string_search(LispWorld *, const char *, LispValue);
LispValue lisp_text_file(LispWorld *, const char *, LispValue);
LispValue lisp_text_console(LispWorld *, const char *, LispValue);
LispValue lisp_sequence_range(LispWorld *, const char *, LispValue);
LispValue lisp_byte_rect(LispWorld *, const char *, LispValue);
LispValue lisp_vector(LispWorld *world, LispValue elements);
bool lisp_eql(LispWorld *, LispValue, LispValue);
bool lisp_equal(LispWorld *, LispValue, LispValue);
LispValue lisp_values_op(LispWorld *, const char *, LispValue);
LispValue lisp_two_values(LispWorld *, LispValue, LispValue);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
