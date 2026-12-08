/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "control.h"
#include "editor.h"
#include "source-map.h"

#include <stdlib.h>
#include <string.h>

/* Keep the editable text in the same band as the compiled closures. */
static LispValue source_symbol(LispWorld *world)
{
    return lisp_intern(world, "*RM-SOURCE*", 11);
}

bool rm_source_known(LispWorld *world)
{
    return !lisp_special_unbound(world, source_symbol(world));
}

const char *rm_installed_source(LispWorld *world)
{
    static char text[RM_SOURCE_BYTES];
    if (!rm_source_known(world)) {
        return "; This save contains a compiled bot from before the editor.\n"
               "; Define BOT here to replace it.";
    }
    LispValue value = lisp_lookup(world, source_symbol(world), LISP_NIL);
    const LispValue *string = lisp_object(world, value, LISP_STRING);
    uint32_t length;
    if (string == NULL || !lisp_utf8_string(string, text, sizeof(text) - 1u, &length)) {
        lisp_error(world, "Saved pilot source is unreadable");
        return NULL;
    }
    text[length] = 0;
    return text;
}

void rm_report(char *out, const char *prefix, const char *detail)
{
    uint32_t n = 0;
    while (*prefix && n < RM_MESSAGE_BYTES - 1) {
        out[n++] = *prefix++;
    }
    while (detail != NULL && *detail && n < RM_MESSAGE_BYTES - 1) {
        out[n++] = *detail++;
    }
    out[n] = 0;
}

enum Field { FORM, NAME, FUNCTION, MACRO, VALUE, FIELDS };
typedef struct SourceForm {
    uint32_t flags, slot;
} SourceForm;

typedef struct Edits {
    LispValue *roots;
    SourceForm *forms;
    uint32_t count, previous, capacity;
    bool bot;
    PilotMap map;
    const char *draft;
    int *fault;
} Edits;

static void line_error(Edits *edits, char *message, const char *at, const char *detail)
{
    if (strncmp(detail, "program-error: ", 15) == 0) {
        detail += 15;
    }
    if (!at || !edits->draft) {
        rm_report(message, "", detail);
        return;
    }
    if (edits->fault) {
        *edits->fault = (int)(at - edits->draft);
    }
    uint32_t line = 1;
    for (const char *ch = edits->draft; ch < at; ch++) {
        if (*ch == '\n') {
            line++;
        }
    }
    char prefix[24] = "Line ";
    char reverse[10];
    uint32_t n = 0, pos = 5;
    do {
        reverse[n++] = (char)('0' + line % 10);
        line /= 10;
    } while (line != 0);
    while (n != 0) {
        prefix[pos++] = reverse[--n];
    }
    prefix[pos++] = ' ';
    prefix[pos] = 0;
    rm_report(message, prefix, detail);
}

static bool stage(LispWorld *world, Edits *edits, LispValue form)
{
    LispValue op, name, tail = form;
    uint32_t slot = LISP_SYM_VALUE;
    if (!lisp_take(world, &tail, &op)) {
        lisp_error(world, "Start a definition with (defun bot () :forward)");
        return false;
    }
    if (lisp_named(world, op, "DEFUN")) {
        slot = LISP_SYM_FUNCTION;
    } else if (lisp_named(world, op, "DEFMACRO")) {
        slot = LISP_SYM_MACRO;
    } else if (!lisp_named(world, op, "DEFVAR") && !lisp_named(world, op, "DEFPARAMETER")) {
        lisp_error(world, "Put actions inside a function, like (defun bot () :forward)");
        return false;
    }
    LispValue name_site = tail;
    if (!lisp_take(world, &tail, &name) || !lisp_bindable(world, name)) {
        edits->map.fault = rm_map_position(&edits->map, name_site);
        lisp_error(world, "Give the definition a name, like BOT in (defun bot () :forward)");
        return false;
    }
    if (slot == LISP_SYM_FUNCTION && lisp_named(world, name, "BOT")) {
        LispValue args, site = tail;
        if (!lisp_take(world, &tail, &args) || args != LISP_NIL) {
            edits->map.fault = rm_map_position(&edits->map, site);
            lisp_error(world, "Give BOT an empty input list, like (defun bot () :forward)");
            return false;
        }
        edits->bot = true;
    }
    LispValue *s = lisp_object(world, name, LISP_SYMBOL);
    LispValue *r = edits->roots + edits->count * FIELDS;
    lisp_store(world, &r[FORM], form);
    lisp_store(world, &r[NAME], name);
    lisp_store(world, &r[FUNCTION], s[LISP_SYM_FUNCTION]);
    lisp_store(world, &r[MACRO], s[LISP_SYM_MACRO]);
    lisp_store(world, &r[VALUE], s[LISP_SYM_VALUE]);
    edits->forms[edits->count++] = (SourceForm){s[LISP_SYM_FLAGS], slot};
    return true;
}

static const char *reader_hint(const char *detail, char at)
{
    if (strcmp(detail, "reader-error: incomplete list") == 0) {
        return "Missing closing parenthesis. Match each ( with a ).";
    }
    if (strcmp(detail, "reader-error: expected a form") == 0 && at == ')') {
        return "Unexpected ). Check for an extra closing parenthesis.";
    }
    if (strcmp(detail, "reader-error: incomplete string") == 0) {
        return "Unfinished string. Close the text with a double quote.";
    }
    if (strcmp(detail, "reader-error: empty keyword") == 0) {
        return "Give the colon a name, like :forward.";
    }
    return detail;
}

static bool read_forms(LispWorld *world, Edits *edits, const char *source, char *message)
{
    LispReadTrace *trace = edits->draft ? &edits->map.trace : NULL;
    for (;;) {
        const char *start;
        LispValue form;
        bool read = lisp_read_traced(world, &source, &form, &start, trace);
        if (!read && world->error == NULL) {
            return true;
        }
        if (!read) {
            line_error(edits, message, trace && trace->fault ? trace->fault : start,
                       reader_hint(world->error, *source));
            return false;
        }
        if (edits->count >= edits->capacity || !stage(world, edits, form)) {
            line_error(edits, message, edits->map.fault ? edits->map.fault : start,
                       world->error ? world->error : "Too many definitions");
            return false;
        }
    }
}

static void restore_names(LispWorld *world, const Edits *edits)
{
    for (uint32_t i = 0; i < edits->count; i++) {
        LispValue *r = edits->roots + i * FIELDS;
        LispValue *s = lisp_object(world, r[NAME], LISP_SYMBOL);
        lisp_store(world, &s[LISP_SYM_FUNCTION], r[FUNCTION]);
        lisp_store(world, &s[LISP_SYM_MACRO], r[MACRO]);
        lisp_store(world, &s[LISP_SYM_VALUE], r[VALUE]);
        s[LISP_SYM_FLAGS] = edits->forms[i].flags;
    }
}

static void forget_removed(LispWorld *world, const Edits *edits)
{
    for (uint32_t i = 0; i < edits->previous; i++) {
        LispValue name = edits->roots[i * FIELDS + NAME];
        uint32_t slot = edits->forms[i].slot;
        bool kept = false;
        for (uint32_t j = edits->previous; j < edits->count; j++) {
            if (edits->roots[j * FIELDS + NAME] == name && edits->forms[j].slot == slot) {
                kept = true;
                break;
            }
        }
        if (!kept) {
            LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
            lisp_store(world, &symbol[slot], LISP_UNBOUND);
        }
    }
}

static bool compile(LispWorld *world, Edits *edits, const char *source, char *message)
{
    edits->draft = source;
    edits->previous = edits->count;
    edits->bot = false;
    if (!read_forms(world, edits, source, message)) {
        return false;
    }
    if (!edits->bot) {
        rm_report(message, "Your pilot needs a BOT function. Try (defun bot () :forward)", NULL);
        return false;
    }
    forget_removed(world, edits);
    for (uint32_t i = edits->previous; i < edits->count; i++) {
        rm_eval_mapped(world, &edits->map, edits->roots[i * FIELDS + FORM]);
        if (world->error != NULL) {
            line_error(edits, message, edits->map.fault, world->error);
            restore_names(world, edits);
            return false;
        }
    }
    LispValue symbol = source_symbol(world);
    LispValue text = lisp_string(world, source, (uint32_t)strlen(source));
    if (world->error != NULL) {
        restore_names(world, edits);
        return false;
    }
    lisp_proclaim_special(world, symbol, text, true);
    return true;
}

bool rm_install_source(LispWorld *world, const char *source, char *message, int *fault)
{
    if (fault) {
        *fault = -1;
    }
    const char *old = rm_source_known(world) ? rm_installed_source(world) : "";
    if (old == NULL) {
        return false;
    }
    Edits edits = {0};
    edits.fault = fault;
    /* Even the shortest admissible definition is longer than eight bytes. */
    edits.capacity = (uint32_t)(strlen(old) + strlen(source)) / 8u + 2u;
    edits.roots = calloc(edits.capacity * FIELDS, sizeof(LispValue));
    edits.forms = calloc(edits.capacity, sizeof(SourceForm));
    uint32_t mark = lisp_root_mark(world);
    bool ok = edits.roots != NULL && edits.forms != NULL &&
              lisp_root_push(world, edits.roots, edits.capacity * FIELDS) &&
              read_forms(world, &edits, old, message) && rm_map_open(world, &edits.map, source) &&
              compile(world, &edits, source, message);
    if (!ok && !message[0]) {
        rm_report(message, "Compile failed: ", world->error ? world->error : "out of memory");
    }
    lisp_root_restore(world, mark);
    rm_map_free(&edits.map);
    free(edits.roots);
    free(edits.forms);
    world->error = NULL;
    return ok;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
