/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "condition.h"

#include <cons32.h>
#include <string.h>

typedef struct ConditionClass {
    const char *name;
    uint32_t parent;
} ConditionClass;

enum { GENERAL, WARNING, SERIOUS, STORAGE, ERROR, ARITHMETIC };

static const ConditionClass classes[] = {
    {"CONDITION", GENERAL},
    {"WARNING", GENERAL},
    {"SERIOUS-CONDITION", GENERAL},
    {"STORAGE-CONDITION", SERIOUS},
    {"ERROR", SERIOUS},
    {"ARITHMETIC-ERROR", ERROR},
    {"DIVISION-BY-ZERO", ARITHMETIC},
    {"FIXNUM-OVERFLOW", ARITHMETIC},
    {"TYPE-ERROR", ERROR},
    {"PROGRAM-ERROR", ERROR},
    {"CONTROL-ERROR", ERROR},
    {"UNBOUND-VARIABLE", ERROR},
    {"UNDEFINED-FUNCTION", ERROR},
    {"READER-ERROR", ERROR},
    {"FILE-ERROR", ERROR},
    {"PRINT-ERROR", ERROR},
#ifdef LISP_DEVICE_BRIDGE
    {"DEVICE-ERROR", ERROR}
#endif
};

static uint32_t class_of(LispWorld *world, LispValue kind)
{
    for (uint32_t i = 0; i < sizeof(classes) / sizeof(classes[0]); i++) {
        if (lisp_named(world, kind, classes[i].name)) {
            return i;
        }
    }
    return sizeof(classes) / sizeof(classes[0]);
}

LispValue lisp_condition_new(LispWorld *world, LispValue kind, LispValue report, LispValue fields)
{
    if (class_of(world, kind) >= sizeof(classes) / sizeof(classes[0])) {
        return lisp_error(world, "type-error: unsupported condition kind");
    }
    if (lisp_object(world, report, LISP_STRING) == NULL ||
        (fields != LISP_NIL && lisp_object(world, fields, LISP_VECTOR) == NULL)) {
        return lisp_error(world, "type-error: invalid condition report or fields");
    }
    if (fields == LISP_NIL) {
        fields = lisp_vector(world, LISP_NIL);
        if (world->error != NULL) {
            return LISP_NIL;
        }
    }
    LispValue result = lisp_alloc(world, LISP_CONDITION, 3);
    LispValue *record = lisp_object(world, result, LISP_CONDITION);
    if (record != NULL) {
        lisp_store(world, &record[CONDITION_KIND], kind);
        lisp_store(world, &record[CONDITION_REPORT], report);
        lisp_store(world, &record[CONDITION_FIELDS], fields);
    }
    return result;
}

bool lisp_condition_matches(LispWorld *world, LispValue condition, LispValue kind)
{
    const LispValue *record = lisp_object(world, condition, LISP_CONDITION);
    if (record == NULL) {
        return false;
    }
    uint32_t type = class_of(world, record[CONDITION_KIND]);
    uint32_t target = class_of(world, kind);
    if (type >= sizeof(classes) / sizeof(classes[0]) ||
        target >= sizeof(classes) / sizeof(classes[0])) {
        return false;
    }
    for (;;) {
        if (type == target) {
            return true;
        }
        if (type == GENERAL) {
            return false;
        }
        type = classes[type].parent;
    }
}

static uint32_t error_class(const char *message)
{
    for (uint32_t i = 0; i < sizeof(classes) / sizeof(classes[0]); i++) {
        const char *name = classes[i].name;
        uint32_t j = 0;
        while (name[j] != 0 && message[j] != 0) {
            char c = message[j];
            if (c >= 'a' && c <= 'z') {
                c -= 'a' - 'A';
            }
            if (c != name[j]) {
                break;
            }
            j++;
        }
        if (name[j] == 0 && (message[j] == 0 || message[j] == ':')) {
            return i;
        }
    }
    return ERROR;
}

static LispValue text(LispWorld *world, const char *string)
{
    return lisp_string(world, string, (uint32_t)strlen(string));
}

LispValue lisp_condition_from_error(LispWorld *world, const char *message)
{
    uint32_t type = error_class(message);
    const char *kind = classes[type].name;
    LispValue symbol = lisp_intern(world, kind, (uint32_t)strlen(kind));
    LispValue report = text(world, message);
    if (world->error == NULL) {
        return lisp_condition_new(world, symbol, report, LISP_NIL);
    }
    return LISP_NIL;
}

void lisp_condition_start(LispWorld *world)
{
    /* Keep the top-level restart available when the arena is exhausted. */
    (void)lisp_intern(world, "ABORT", 5);
    LispValue condition = lisp_condition_from_error(world, "storage-condition: arena exhausted");
    if (world->error == NULL) {
        lisp_store(world, &world->emergency_condition, condition);
    } else {
        world->error = NULL;
    }
}

void lisp_condition_report(LispWorld *world, LispValue condition)
{
    const LispValue *record = lisp_object(world, condition, LISP_CONDITION);
    if (record != NULL) {
        lisp_print_aesthetic(world, record[CONDITION_REPORT]);
    } else {
        cons32_puts("storage-condition: cannot allocate condition");
    }
}

static bool initarg(LispWorld *world, LispValue key, const char *name)
{
    const LispValue *symbol = lisp_object(world, key, LISP_SYMBOL);
    if (symbol == NULL || symbol[LISP_SYM_PACKAGE] != LISP_KEYWORD_PACKAGE) {
        return false;
    }
    const LispValue *text = lisp_object(world, symbol[LISP_SYM_NAME], LISP_STRING);
    uint32_t count = (uint32_t)strlen(name);
    if (text == NULL || text[0] != count) {
        return false;
    }
    for (uint32_t i = 0; i < count; i++) {
        if (text[i + 1u] != (uint8_t)name[i]) {
            return false;
        }
    }
    return true;
}

static LispValue new_from_args(LispWorld *world, LispValue args)
{
    LispValue kind, key, item;
    LispValue report = LISP_UNBOUND, fields = LISP_NIL;
    bool fields_given = false;
    if (!lisp_take(world, &args, &kind)) {
        return lisp_error(world, "program-error: MAKE-CONDITION needs a kind");
    }
    uint32_t type = class_of(world, kind);
    if (type >= sizeof(classes) / sizeof(classes[0])) {
        return lisp_error(world, "type-error: unsupported condition kind");
    }
    while (args != LISP_NIL) {
        if (!lisp_take(world, &args, &key) || !lisp_take(world, &args, &item)) {
            return lisp_error(world, "program-error: invalid condition initargs");
        }
        if (initarg(world, key, "REPORT") && report == LISP_UNBOUND) {
            report = item;
        } else if (initarg(world, key, "FIELDS") && !fields_given) {
            fields = item;
            fields_given = true;
        } else {
            return lisp_error(world, "program-error: invalid condition initarg");
        }
    }
    if (report == LISP_UNBOUND) {
        report = text(world, classes[type].name);
    }
    return world->error == NULL ? lisp_condition_new(world, kind, report, fields) : LISP_NIL;
}

LispValue lisp_condition_op(LispWorld *world, const char *name, LispValue args)
{
    if (strcmp(name, "MAKE-CONDITION") == 0) {
        return new_from_args(world, args);
    }
    LispValue condition;
    if (!lisp_take(world, &args, &condition) || args != LISP_NIL) {
        return lisp_error(world, "program-error: condition accessor takes one argument");
    }
    const LispValue *record = lisp_object(world, condition, LISP_CONDITION);
    if (record == NULL) {
        return lisp_error(world, "type-error: expected a condition");
    }
    if (strcmp(name, "CONDITION-KIND") == 0) {
        return record[CONDITION_KIND];
    }
    return strcmp(name, "CONDITION-REPORT") == 0 ? record[CONDITION_REPORT] : record[CONDITION_FIELDS];
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
