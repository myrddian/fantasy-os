#include "control.h"
#include "editor.h"
#include "source.h"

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
    uint32_t flags, line, slot;
} SourceForm;

typedef struct Edits {
    LispValue *roots;
    SourceForm *forms;
    uint32_t count, previous, capacity;
    bool bot;
} Edits;

static void line_error(char *message, uint32_t line, const char *detail)
{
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

static bool stage(LispWorld *world, Edits *edits, LispValue form, uint32_t line)
{
    LispValue op, name, tail = form;
    if (!lisp_take(world, &tail, &op) || !lisp_take(world, &tail, &name) ||
        !lisp_bindable(world, name)) {
        lisp_error(world, "Expected a named Lisp definition");
        return false;
    }
    uint32_t slot = LISP_SYM_VALUE;
    if (lisp_named(world, op, "DEFUN")) {
        slot = LISP_SYM_FUNCTION;
        if (lisp_named(world, name, "BOT")) {
            LispValue args;
            if (!lisp_take(world, &tail, &args) || args != LISP_NIL) {
                lisp_error(world, "BOT takes zero arguments");
                return false;
            }
            edits->bot = true;
        }
    } else if (lisp_named(world, op, "DEFMACRO")) {
        slot = LISP_SYM_MACRO;
    } else if (!lisp_named(world, op, "DEFVAR") && !lisp_named(world, op, "DEFPARAMETER")) {
        lisp_error(world, "Expected DEFUN, DEFMACRO, DEFVAR or DEFPARAMETER");
        return false;
    }
    LispValue *s = lisp_object(world, name, LISP_SYMBOL);
    LispValue *r = edits->roots + edits->count * FIELDS;
    lisp_store(world, &r[FORM], form);
    lisp_store(world, &r[NAME], name);
    lisp_store(world, &r[FUNCTION], s[LISP_SYM_FUNCTION]);
    lisp_store(world, &r[MACRO], s[LISP_SYM_MACRO]);
    lisp_store(world, &r[VALUE], s[LISP_SYM_VALUE]);
    edits->forms[edits->count++] = (SourceForm){s[LISP_SYM_FLAGS], line, slot};
    return true;
}

static bool read_forms(LispWorld *world, Edits *edits, const char *source, char *message)
{
    const char *at = source;
    uint32_t line = 1;
    for (;;) {
        const char *start;
        LispValue form;
        bool read = lisp_read_located(world, &source, &form, &start);
        while (at < start) {
            if (*at++ == '\n') {
                line++;
            }
        }
        if (!read && world->error == NULL) {
            return true;
        }
        if (!read || edits->count >= edits->capacity || !stage(world, edits, form, line)) {
            line_error(message, line, world->error ? world->error : "Too many definitions");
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
    edits->previous = edits->count;
    edits->bot = false;
    if (!read_forms(world, edits, source, message)) {
        return false;
    }
    if (!edits->bot) {
        rm_report(message, "Define a zero-argument function named BOT", NULL);
        return false;
    }
    forget_removed(world, edits);
    for (uint32_t i = edits->previous; i < edits->count; i++) {
        lisp_eval(world, edits->roots[i * FIELDS + FORM], LISP_NIL, 0);
        if (world->error != NULL) {
            line_error(message, edits->forms[i].line, world->error);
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

bool rm_install_source(LispWorld *world, const char *source, char *message)
{
    const char *old = rm_source_known(world) ? rm_installed_source(world) : "";
    if (old == NULL) {
        return false;
    }
    Edits edits = {0};
    /* Even the shortest admissible definition is longer than eight bytes. */
    edits.capacity = (uint32_t)(strlen(old) + strlen(source)) / 8u + 2u;
    edits.roots = calloc(edits.capacity * FIELDS, sizeof(LispValue));
    edits.forms = calloc(edits.capacity, sizeof(SourceForm));
    uint32_t mark = lisp_root_mark(world);
    bool ok = edits.roots != NULL && edits.forms != NULL &&
              lisp_root_push(world, edits.roots, edits.capacity * FIELDS) &&
              read_forms(world, &edits, old, message) && compile(world, &edits, source, message);
    if (!ok && !message[0]) {
        rm_report(message, "Compile failed: ", world->error ? world->error : "out of memory");
    }
    lisp_root_restore(world, mark);
    free(edits.roots);
    free(edits.forms);
    world->error = NULL;
    return ok;
}
