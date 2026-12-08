/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "condition.h"
#include "fixed.h"
#include "hash.h"
#include "module.h"
#include "output.h"
#include "primitive_slots.h"
#include "structures.h"

#define BUILTIN_SHIFT 16u
#define BUILTIN_MISS 0xffffu

typedef LispValue (*Builtin)(LispWorld *, const char *, LispValue);

static LispValue missing_argument(LispWorld *world, const char *name, LispValue args)
{
    (void)name;
    LispValue value;
    if (!lisp_take(world, &args, &value) || args != LISP_NIL) {
        return lisp_error(world, "program-error: expected one argument slot");
    }
    return value == LISP_UNBOUND ? LISP_TRUE : LISP_NIL;
}

static LispValue proclaimed_special(LispWorld *world, const char *name, LispValue args)
{
    (void)name;
    LispValue symbol, declarations;
    if (!lisp_take(world, &args, &symbol) || !lisp_take(world, &args, &declarations) ||
        args != LISP_NIL) {
        return lisp_error(world, "program-error: expected a variable name and declarations");
    }
    return lisp_proclaimed_special(world, symbol) ||
           lisp_declared_special(world, declarations, symbol) ? LISP_TRUE : LISP_NIL;
}

static LispValue stringp(LispWorld *world, const char *name, LispValue args)
{
    (void)name;
    LispValue item;
    if (!lisp_take(world, &args, &item) || args != LISP_NIL) {
        return lisp_error(world, "program-error: STRINGP takes one argument");
    }
    return lisp_object(world, item, LISP_STRING) == NULL ? LISP_NIL : LISP_TRUE;
}

static LispValue compare_eq(LispWorld *world, const char *name, LispValue arguments)
{
    LispValue left, right;
    if (!lisp_take(world, &arguments, &left) || !lisp_take(world, &arguments, &right) ||
        arguments != LISP_NIL) {
        return lisp_error(world, "program-error: equality takes two arguments");
    }
    return (name[2] != 0 ? lisp_eql(world, left, right) : left == right) ? LISP_TRUE : LISP_NIL;
}

static LispValue arithmetic(LispWorld *world, const char *name, LispValue arguments)
{
    return lisp_arithmetic(world, name[0], arguments);
}

/* Entries without a C handler have a dedicated path in the apply frame. */

typedef struct BuiltinEntry {
    const char *name;
    Builtin call;
    enum FastPrimitive fast;
} BuiltinEntry;

static const BuiltinEntry builtins[] = {
    {"+", arithmetic, FAST_ADD},
    {"-", arithmetic, FAST_SUB},
    {"*", arithmetic, FAST_NONE},
    {"/", arithmetic, FAST_NONE},
    {"%JOIN-NAME", lisp_join_name, FAST_NONE},
    {"STRINGP", stringp, FAST_NONE},
    {"%PUBLISH-FUNCTION", lisp_publish_native, FAST_NONE},
    {"%PUBLISH-MACRO", lisp_publish_native, FAST_NONE},
    {"%DEFINE-STRUCT", lisp_struct_op, FAST_NONE},
    {"%STRUCT-MAKE", lisp_struct_op, FAST_NONE},
    {"%STRUCT-IS", lisp_struct_op, FAST_NONE},
    {"%STRUCT-COPY", lisp_struct_op, FAST_NONE},
    {"%STRUCT-SLOT", lisp_struct_op, FAST_FIELD},
    {"%STRUCT-ACCESSOR", lisp_struct_op, FAST_NONE},
    {"%STRUCT-ACCESSOR-SET", lisp_struct_op, FAST_NONE},
    {"%METHOD-PUBLISH", lisp_method_publish, FAST_NONE},
    {"MAKE-HASH-TABLE", lisp_hash_op, FAST_NONE},
    {"GETHASH", lisp_hash_op, FAST_NONE},
    {"%HASH-SET", lisp_hash_op, FAST_NONE},
    {"REMHASH", lisp_hash_op, FAST_NONE},
    {"CLRHASH", lisp_hash_op, FAST_NONE},
    {"HASH-TABLE-COUNT", lisp_hash_op, FAST_NONE},
    {"%MISSING-ARGUMENT-P", missing_argument, FAST_NONE},
    {"%PROCLAIMED-SPECIAL-P", proclaimed_special, FAST_NONE},
    {"FX", lisp_fixed_op, FAST_NONE},
    {"FX-TRUNCATE", lisp_fixed_op, FAST_NONE},
    {"FX+", lisp_fixed_op, FAST_NONE},
    {"FX-", lisp_fixed_op, FAST_NONE},
    {"FX*", lisp_fixed_op, FAST_NONE},
    {"FX/", lisp_fixed_op, FAST_NONE},
    {"FX-SIN", lisp_fixed_op, FAST_NONE},
    {"FX-COS", lisp_fixed_op, FAST_NONE},
    {"READ", NULL, FAST_NONE},
    {"PRINT", lisp_console_op, FAST_NONE},
    {"PRIN1", lisp_console_op, FAST_NONE},
    {"PRINC", lisp_console_op, FAST_NONE},
    {"FORMAT", lisp_console_op, FAST_NONE},
    {"MAKE-CONDITION", lisp_condition_op, FAST_NONE},
    {"CONDITION-KIND", lisp_condition_op, FAST_NONE},
    {"CONDITION-REPORT", lisp_condition_op, FAST_NONE},
    {"CONDITION-FIELDS", lisp_condition_op, FAST_NONE},
    {"VALUES", lisp_values_op, FAST_NONE},
    {"VALUES-LIST", lisp_values_op, FAST_NONE},
    {"EQ", compare_eq, FAST_EQ},
    {"EQL", compare_eq, FAST_EQL},
    {"EQUAL", lisp_list_op, FAST_NONE},
    {"CONS", lisp_list_op, FAST_CONS},
    {"CAR", lisp_list_op, FAST_CAR},
    {"CDR", lisp_list_op, FAST_CDR},
    {"LIST", lisp_list_op, FAST_NONE},
    {"LIST*", lisp_list_op, FAST_NONE},
    {"APPEND", lisp_list_op, FAST_NONE},
    {"REVERSE", lisp_list_op, FAST_NONE},
    {"LENGTH", lisp_list_op, FAST_LEN},
    {"NTH", lisp_list_op, FAST_NONE},
    {"NULL", lisp_list_op, FAST_NIL},
    {"NOT", lisp_list_op, FAST_NIL},
    {"ATOM", lisp_list_op, FAST_NONE},
    {"CONSP", lisp_list_op, FAST_NONE},
    {"SYMBOLP", lisp_list_op, FAST_NONE},
    {"NUMBERP", lisp_list_op, FAST_NONE},
    {"RPLACA", lisp_list_op, FAST_NONE},
    {"RPLACD", lisp_list_op, FAST_NONE},
    {"AREF", lisp_sequence_op, FAST_AREF},
    {"CHAR", lisp_sequence_op, FAST_NONE},
    {"VECTOR", lisp_sequence_op, FAST_NONE},
    {"MAKE-ARRAY", lisp_sequence_op, FAST_NONE},
    {"MAKE-BYTE-VECTOR", lisp_sequence_op, FAST_NONE},
    {"BYTE-REF", lisp_sequence_op, FAST_BYTE_REF},
    {"SYMBOL-NAME", lisp_sequence_op, FAST_NONE},
    {"CHAR-CODE", lisp_sequence_op, FAST_NONE},
    {"CODE-CHAR", lisp_sequence_op, FAST_NONE},
    {"%VECTOR-SET", lisp_sequence_op, FAST_NONE},
    {"%BYTE-SET", lisp_sequence_op, FAST_NONE},
    {"%CHAR-SET", lisp_sequence_op, FAST_NONE},
    {"%CC-PACK-BLOCK", lisp_pack_block, FAST_NONE},
    {"%CC-ERROR", lisp_compiler_error, FAST_NONE},
    {"%CC-ARITY", lisp_compiler_arity, FAST_NONE},
    {"%CC-BINDING-NAME", lisp_compiler_binding_name, FAST_NONE},
    {"INTERN", lisp_sequence_op, FAST_NONE},
    {"GENSYM", lisp_sequence_op, FAST_NONE},
    {"1+", lisp_integer_op, FAST_INC},
    {"1-", lisp_integer_op, FAST_DEC},
    {"=", lisp_integer_op, FAST_NUMEQ},
    {"<", lisp_integer_op, FAST_LT},
    {">", lisp_integer_op, FAST_GT},
    {"<=", lisp_integer_op, FAST_LE},
    {">=", lisp_integer_op, FAST_GE},
    {"/=", lisp_integer_op, FAST_NONE},
    {"TRUNCATE", lisp_integer_op, FAST_NONE},
    {"MOD", lisp_integer_op, FAST_NONE},
    {"ASH", lisp_integer_op, FAST_NONE},
    {"LOGAND", lisp_integer_op, FAST_NONE},
    {"LOGIOR", lisp_integer_op, FAST_NONE},
    {"LOGXOR", lisp_integer_op, FAST_NONE},
    {"LOGNOT", lisp_integer_op, FAST_NONE},
    {"FUNCALL", NULL, FAST_NONE},
    {"APPLY", NULL, FAST_NONE},
    {"MACROEXPAND", NULL, FAST_NONE},
    {"MACROEXPAND-1", NULL, FAST_NONE},
    {"COPY-BYTE-VECTOR-RANGE", lisp_sequence_range, FAST_NONE},
    {"FILL-BYTE-VECTOR-RANGE", lisp_sequence_range, FAST_NONE},
    {"COPY-STRING-RANGE", lisp_sequence_range, FAST_NONE},
    {"FILL-STRING-RANGE", lisp_sequence_range, FAST_NONE},
    {"COPY-VECTOR-RANGE", lisp_sequence_range, FAST_NONE},
    {"FILL-VECTOR-RANGE", lisp_sequence_range, FAST_NONE},
    {"EVAL", NULL, FAST_NONE},
    {"MAKE-STRING", lisp_sequence_op, FAST_NONE},
    {"STRING-SEARCH", lisp_string_search, FAST_NONE},
    {"READ-TEXT-FILE", lisp_text_file, FAST_NONE},
    {"WRITE-TEXT-FILE", lisp_text_file, FAST_NONE},
    {"CONSOLE-ROW", lisp_text_console, FAST_NONE},
    {"CONSOLE-SIZE", lisp_text_console, FAST_NONE},
    {"CONSOLE-PENDING-P", lisp_text_console, FAST_NONE},
    {"CONSOLE-CURSOR", lisp_text_console, FAST_NONE},
    {"CONSOLE-CLEAR", lisp_text_console, FAST_NONE},
    {"COPY-BYTE-RECT", lisp_byte_rect, FAST_NONE},
    {"FILL-BYTE-RECT", lisp_byte_rect, FAST_NONE},
};

static const BuiltinEntry *find_builtin(LispWorld *world, LispValue name)
{
    LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    if (symbol == NULL || symbol[LISP_SYM_PACKAGE] != LISP_USER_PACKAGE) {
        return NULL;
    }
    uint32_t cached = symbol[LISP_SYM_FLAGS] >> BUILTIN_SHIFT;
    if (cached == BUILTIN_MISS) {
        return NULL;
    }
    if (cached != 0) {
        return &builtins[cached - 1u];
    }
    for (uint32_t i = 0; i < sizeof(builtins) / sizeof(builtins[0]); i++) {
        if (lisp_named(world, name, builtins[i].name)) {
            symbol[LISP_SYM_FLAGS] |= (i + 1u) << BUILTIN_SHIFT;
            return &builtins[i];
        }
    }
    symbol[LISP_SYM_FLAGS] |= BUILTIN_MISS << BUILTIN_SHIFT;
    return NULL;
}

bool lisp_builtin_named(LispWorld *world, LispValue name)
{
#ifdef LISP_DEVICE_BRIDGE
    if (lisp_named(world, name, "DEVICE-CALL")) {
        return true;
    }
#endif
    return find_builtin(world, name) != NULL || lisp_is_process_call(world, name) ||
           lisp_condition_named(world, name);
}

bool lisp_apply_builtin(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    const BuiltinEntry *entry = find_builtin(world, frame->slots[0]);
    if (entry == NULL || entry->call == NULL) {
        return false;
    }
    frame->values = LISP_UNBOUND;
    LispValue result = entry->call(world, entry->name, frame->slots[1]);
    lisp_return_values(world, process, result, frame->values);
    return true;
}

enum FastPrimitive lisp_cached_primitive(const LispValue *symbol)
{
    uint32_t cached = symbol[LISP_SYM_FLAGS] >> BUILTIN_SHIFT;
    if (symbol[LISP_SYM_PACKAGE] != LISP_USER_PACKAGE || cached == 0 ||
        cached > sizeof(builtins) / sizeof(builtins[0])) {
        return FAST_NONE;
    }
    return builtins[cached - 1u].fast;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
