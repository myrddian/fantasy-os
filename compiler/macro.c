#include "preproc_internal.h"

#include "diag.h"

#include <string.h>

/* The macro table, #define (C99 6.10.3) and #undef (6.10.3.5), and the predefined macros. */

static unsigned hash_name(const char *name)
{
    unsigned h = 5381u;

    for (; *name != '\0'; name++) {
        h = h * 33u + (unsigned char)*name;
    }
    return h % MACRO_BUCKETS;
}

Macro *macro_find(Pp *pp, const char *name)
{
    Macro *m;

    for (m = pp->macros[hash_name(name)]; m != NULL; m = m->next) {
        if (strcmp(m->name, name) == 0) {
            return m;
        }
    }
    return NULL;
}

static void macro_remove(Pp *pp, const char *name)
{
    Macro **link = &pp->macros[hash_name(name)];

    for (; *link != NULL; link = &(*link)->next) {
        if (strcmp((*link)->name, name) == 0) {
            *link = (*link)->next;
            return;
        }
    }
}

static void macro_add(Pp *pp, Macro *m)
{
    unsigned h = hash_name(m->name);

    m->next = pp->macros[h];
    pp->macros[h] = m;
}

static void error_at(const Token *t, const char *message, const char *name)
{
    diag_error(t->file, t->line, t->col, message, name);
}

static void diag_at(const Token *t, const char *message)
{
    diag_error(t->file, t->line, t->col, "%s", message);
}

/* Reads "( params )" starting at the '('. Returns the token after ')', or NULL on error. */
static Token *parse_params(Pp *pp, Macro *m, Token *t)
{
    int capacity = 0;
    Token *scan;

    for (scan = t; scan->kind != TK_EOF; scan = scan->next) {
        capacity++;
    }
    m->params = arena_alloc(pp->arena, sizeof *m->params * (size_t)capacity);
    m->is_function = 1;
    t = t->next;
    if (token_is(t, ")")) {
        return t->next;
    }
    for (;;) {
        int i;

        if (token_is(t, "...")) {
            m->is_variadic = 1;
            m->params[m->param_count++] = "__VA_ARGS__";
            t = t->next;
            if (!token_is(t, ")")) {
                diag_at(t, "expected ')' after '...'");
                return NULL;
            }
            return t->next;
        }
        if (t->kind != TK_IDENT || strcmp(t->text, "__VA_ARGS__") == 0) {
            error_at(t, "expected parameter name, found '%s'", t->text);
            return NULL;
        }
        for (i = 0; i < m->param_count; i++) {
            if (strcmp(m->params[i], t->text) == 0) {
                error_at(t, "duplicate macro parameter '%s'", t->text);
                return NULL;
            }
        }
        m->params[m->param_count++] = t->text;
        t = t->next;
        if (token_is(t, ")")) {
            return t->next;
        }
        if (!token_is(t, ",")) {
            error_at(t, "expected ',' or ')' in macro parameters, found '%s'", t->text);
            return NULL;
        }
        t = t->next;
    }
}

static int is_param(const Macro *m, const Token *t)
{
    int i;

    for (i = 0; i < m->param_count; i++) {
        if (t->kind == TK_IDENT && strcmp(m->params[i], t->text) == 0) {
            return 1;
        }
    }
    return 0;
}

/* Checks the constraints of C99 6.10.3 and 6.10.3.2 on a replacement list. */
static int check_body(const Macro *m)
{
    const Token *t;

    for (t = m->body; t != NULL; t = t->next) {
        if (token_is(t, "##") && (t == m->body || t->next == NULL)) {
            diag_at(t, "'##' cannot appear at either end of a macro expansion");
            return 0;
        }
        if (m->is_function && token_is(t, "#") && (t->next == NULL || !is_param(m, t->next))) {
            diag_at(t, "'#' is not followed by a macro parameter");
            return 0;
        }
        if (!m->is_variadic && t->kind == TK_IDENT && strcmp(t->text, "__VA_ARGS__") == 0) {
            diag_at(t, "__VA_ARGS__ can only appear in a variadic macro");
            return 0;
        }
    }
    return 1;
}

/* Two definitions match when parameters, spellings and whitespace separation agree. */
static int same_definition(const Macro *a, const Macro *b)
{
    const Token *x = a->body;
    const Token *y = b->body;
    int i;

    if (a->is_function != b->is_function || a->is_variadic != b->is_variadic ||
        a->param_count != b->param_count) {
        return 0;
    }
    for (i = 0; i < a->param_count; i++) {
        if (strcmp(a->params[i], b->params[i]) != 0) {
            return 0;
        }
    }
    for (; x != NULL && y != NULL; x = x->next, y = y->next) {
        if (x->kind != y->kind || strcmp(x->text, y->text) != 0) {
            return 0;
        }
        if (x != a->body && ((x->flags & TF_SPACE) != 0) != ((y->flags & TF_SPACE) != 0)) {
            return 0;
        }
    }
    return x == NULL && y == NULL;
}

static Macro *parse_definition(Pp *pp, const Token *directive, Token *line)
{
    Macro *m;
    Token *body;
    Token *t;

    if (line->kind != TK_IDENT) {
        diag_at(line->kind == TK_EOF ? directive : line, "macro name must be an identifier");
        return NULL;
    }
    if (strcmp(line->text, "defined") == 0) {
        error_at(line, "'%s' cannot be used as a macro name", line->text);
        return NULL;
    }
    m = arena_alloc(pp->arena, sizeof *m);
    m->name = line->text;
    body = line->next;
    if (token_is(body, "(") && (body->flags & TF_SPACE) == 0) {
        body = parse_params(pp, m, body);
        if (body == NULL) {
            return NULL;
        }
    }
    m->body = body->kind == TK_EOF ? NULL : body;
    for (t = body; t->kind != TK_EOF; t = t->next) {
        if (t->next->kind == TK_EOF) {
            t->next = NULL;
            break;
        }
    }
    return check_body(m) ? m : NULL;
}

void macro_define(Pp *pp, const Token *directive, Token *line)
{
    Macro *m = parse_definition(pp, directive, line);
    Macro *old;

    if (m == NULL) {
        return;
    }
    old = macro_find(pp, m->name);
    if (old != NULL && old->locked) {
        error_at(line, "cannot redefine predefined macro '%s'", m->name);
    } else if (old != NULL && !same_definition(old, m)) {
        error_at(line, "macro '%s' redefined", m->name);
    } else if (old == NULL) {
        macro_add(pp, m);
    }
}

void macro_undef(Pp *pp, const Token *directive, Token *line)
{
    Macro *m;

    if (line->kind != TK_IDENT) {
        diag_at(line->kind == TK_EOF ? directive : line, "macro name must be an identifier");
        return;
    }
    if (line->next->kind != TK_EOF) {
        error_at(line->next, "extra tokens after #undef %s", line->text);
    }
    m = macro_find(pp, line->text);
    if (m != NULL && m->locked) {
        error_at(line, "cannot undefine predefined macro '%s'", m->name);
    } else if (m != NULL) {
        macro_remove(pp, m->name);
    }
}

/* Expands __FILE__ or __LINE__ at the token at. */
Token *macro_builtin(Pp *pp, const Macro *m, const Token *at)
{
    Token *t = pp_copy(pp, at);
    Buffer text;

    buf_init(&text);
    if (m->kind == MACRO_FILE) {
        t->kind = TK_STRING;
        literal_quote(&text, at->file, (int)strlen(at->file));
    } else {
        char digits[12];
        int n = 0;
        unsigned value = (unsigned)at->line;

        t->kind = TK_NUMBER;
        do {
            digits[n++] = (char)('0' + value % 10u);
            value /= 10u;
        } while (value != 0u);
        while (n > 0) {
            buf_putc(&text, digits[--n]);
        }
    }
    t->text = memcpy(arena_alloc(pp->arena, text.len + 1u), text.data, text.len + 1u);
    t->len = (int)text.len;
    buf_free(&text);
    t->next = at->next;
    return t;
}

static void predefine(Pp *pp, const char *text, MacroKind kind)
{
    Token *line = lex_text(pp->arena, "<built-in>", text, DIALECT_C);
    Macro *m = parse_definition(pp, line, line);

    m->kind = kind;
    m->locked = 1;
    macro_add(pp, m);
}

/* CONS-32 is freestanding, so __STDC_HOSTED__ is 0. __DATE__ and __TIME__ are not defined:
 * output must not depend on the clock. */
void macro_init(Pp *pp)
{
    predefine(pp, "__FILE__", MACRO_FILE);
    predefine(pp, "__LINE__", MACRO_LINE);
    predefine(pp, "__STDC__ 1", MACRO_NORMAL);
    predefine(pp, "__STDC_VERSION__ 199901L", MACRO_NORMAL);
    predefine(pp, "__STDC_HOSTED__ 0", MACRO_NORMAL);
    predefine(pp, "__CONS32__ 1", MACRO_NORMAL);
    if (pp->dialect == DIALECT_HOLYC) {
        predefine(pp, "__HOLYC32__ 1", MACRO_NORMAL);
    }
}
