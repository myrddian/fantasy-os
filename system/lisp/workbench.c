/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "workbench.h"
#include "module.h"
#include "output.h"
#include "source.h"

#include <cons32.h>
#include <kernel.h>
#include <stdlib.h>
#include <string.h>

typedef struct Definition {
    struct Definition *next;
    LispValue name;
    uint32_t line, column, version;
    LispPreview parameters, documentation;
    char path[LISP_PATH_BYTES];
} Definition;

/* One workbench per REPL task. Recorded names belong to the rooted intern table. */
static Definition *definitions;

void lisp_preview_value(LispWorld *world, LispValue value, bool readable, LispPreview *preview)
{
    preview->length = lisp_render_preview(world, value, readable, preview->text,
                                          sizeof(preview->text), &preview->truncated);
}

void lisp_preview_console(const LispPreview *preview)
{
    uint32_t offset = 0;
    while (offset < preview->length) {
        uint32_t scalar;
        uint32_t width =
            lisp_utf8_decode(preview->text + offset, preview->length - offset, &scalar);
        if (width == 0) {
            break;
        }
        if (scalar == '\n') {
            cons32_putc('\n');
        } else {
            lisp_echo_scalar(scalar);
        }
        offset += width;
    }
    if (preview->truncated) {
        cons32_puts("...");
    }
}

static Definition **definition_slot(LispValue name)
{
    Definition **slot = &definitions;
    while (*slot != NULL && (*slot)->name != name) {
        slot = &(*slot)->next;
    }
    return slot;
}

static bool source_definition(LispWorld *world, LispValue name, LispValue *parameters,
                              LispValue *doc)
{
    const LispSourceLocation *source = world->source_location;
    const LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    if (source == NULL || symbol[LISP_SYM_PACKAGE] != LISP_USER_PACKAGE) {
        return false;
    }
    LispValue form = source->form, operator, defined;
    if (!lisp_take(world, &form, &operator) ||
        !(lisp_named(world, operator, "DEFUN") || lisp_named(world, operator, "DEFMACRO")) ||
        !lisp_take(world, &form, &defined) || defined != name ||
        !lisp_take(world, &form, parameters)) {
        return false;
    }
    if (!lisp_take(world, &form, doc) || form == LISP_NIL ||
        lisp_object(world, *doc, LISP_STRING) == NULL) {
        *doc = LISP_NIL;
    }
    return true;
}

static void definition_published(LispWorld *world, LispValue name)
{
    Definition **slot = definition_slot(name);
    Definition *old = *slot;
    if (old != NULL) {
        *slot = old->next;
        free(old);
    }
    LispValue parameters, doc;
    if (!source_definition(world, name, &parameters, &doc)) {
        return;
    }
    Definition *definition = malloc(sizeof(*definition));
    const LispSourceLocation *source = world->source_location;
    if (definition == NULL) {
        return;
    }
    if (!lisp_workbench_path(source->path, definition->path)) {
        free(definition);
        return;
    }
    definition->name = name;
    definition->line = source->line;
    definition->column = source->column;
    definition->version = source->version;
    definition->documentation.length = 0;
    lisp_preview_value(world, parameters, true, &definition->parameters);
    if (doc != LISP_NIL) {
        lisp_preview_value(world, doc, true, &definition->documentation);
    }
    definition->next = definitions;
    definitions = definition;
}

void lisp_workbench_start(LispWorld *world)
{
    world->definition_published = definition_published;
}

static void show_location(const Definition *definition)
{
    if (definition == NULL) {
        cons32_puts("Source: unavailable\n");
        return;
    }
    KFileStat file;
    bool current = FileStat(definition->path, &file) == 0 && file.is_dir == 0 &&
                   file.stamp == definition->version;
    Print("Source: %s:%u:%u (version %u, %s)\n", definition->path, definition->line,
          definition->column, definition->version, current ? "current" : "stale");
}

static void show_parameters(LispWorld *world, LispValue function, const Definition *definition)
{
    if (definition != NULL) {
        cons32_puts("Arguments: ");
        lisp_preview_console(&definition->parameters);
        cons32_putc('\n');
        if (definition->documentation.length != 0) {
            cons32_puts("Documentation: ");
            lisp_preview_console(&definition->documentation);
            cons32_putc('\n');
        }
        return;
    }
    const LispValue *native = lisp_native_descriptor(world, function);
    if (native != NULL && native[LISP_CODE_PARAMS] == LISP_UNBOUND) {
        Print("Required arguments: %u\n", native[LISP_CODE_ARGS]);
        return;
    }
    const LispValue *closure = lisp_object(world, function, LISP_CLOSURE);
    const LispValue *body =
        closure == NULL ? NULL : lisp_object(world, closure[0], LISP_INTERPRETED_BODY);
    if (native != NULL || body != NULL) {
        LispPreview preview;
        lisp_preview_value(world, native == NULL ? body[0] : native[LISP_CODE_PARAMS], true,
                           &preview);
        cons32_puts("Arguments: ");
        lisp_preview_console(&preview);
        cons32_putc('\n');
    }
}

static void describe(LispWorld *world, LispValue name, const Definition *definition)
{
    const LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    const char *kind = "unbound symbol";
    const char *implementation = "";
    LispValue function = LISP_UNBOUND;
    if (name == LISP_NIL || name == LISP_TRUE) {
        kind = "constant";
    } else if (symbol[LISP_SYM_PACKAGE] == LISP_KEYWORD_PACKAGE) {
        kind = "keyword";
    } else if (symbol[LISP_SYM_MACRO] != LISP_UNBOUND) {
        kind = "macro";
        function = symbol[LISP_SYM_MACRO];
    } else if (symbol[LISP_SYM_FUNCTION] != LISP_UNBOUND) {
        kind = "function";
        function = symbol[LISP_SYM_FUNCTION];
    } else if (lisp_syntax_named(world, name)) {
        kind = "special operator";
    } else if (lisp_builtin_named(world, name)) {
        kind = "built-in function";
    } else if ((symbol[LISP_SYM_FLAGS] & LISP_SPECIAL) != 0 ||
               symbol[LISP_SYM_VALUE] != LISP_UNBOUND) {
        kind = "variable";
    }
    const LispValue *closure = lisp_object(world, function, LISP_CLOSURE);
    if (lisp_native_descriptor(world, function) != NULL) {
        implementation = " (native)";
    } else if (closure != NULL && lisp_object(world, closure[0], LISP_INTERPRETED_BODY) != NULL) {
        implementation = " (interpreted)";
    } else if (closure != NULL && lisp_object(world, closure[0], LISP_METHOD_BODY) != NULL) {
        kind = "generic function";
    }
    lisp_print(world, name);
    Print("  %s%s\n", kind, implementation);
    show_parameters(world, function, definition);
}

bool lisp_workbench_command(LispWorld *world, const char *line)
{
    bool summary = strncmp(line, ":describe", 9) == 0 && (line[9] == ' ' || line[9] == 0);
    bool location =
        strncmp(line, ":find-definition", 16) == 0 && (line[16] == ' ' || line[16] == 0);
    if (!summary && !location) {
        return false;
    }
    LispValue name;
    if (!lisp_read(world, line + (summary ? 9 : 16), &name) ||
        (name != LISP_NIL && name != LISP_TRUE && lisp_object(world, name, LISP_SYMBOL) == NULL)) {
        if (world->error == NULL) {
            lisp_error(world, "program-error: expected a symbol name");
        }
        return true;
    }
    const Definition *definition = *definition_slot(name);
    if (summary) {
        describe(world, name, definition);
    }
    show_location(definition);
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
