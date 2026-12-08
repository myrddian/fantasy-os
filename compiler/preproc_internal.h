/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_PREPROC_INTERNAL_H
#define CONS32_COMPILER_PREPROC_INTERNAL_H

/* Shared state of the preprocessor files: preproc*.c, macro*.c, hideset.c and literal.c. */

#include "buffer.h"
#include "token.h"

#define MACRO_BUCKETS 256
#define MAX_INCLUDE_DEPTH 200

/* The macros a token came out of (C99 6.10.3.4): they may not expand it again. */
struct HideSet {
    const char *name;
    HideSet *next;
};

typedef enum MacroKind { MACRO_NORMAL, MACRO_FILE, MACRO_LINE } MacroKind;

typedef struct Macro {
    const char *name;
    MacroKind kind;
    int locked; /* predefined: #define and #undef reject it */
    int is_function;
    int is_variadic; /* the last parameter is __VA_ARGS__ */
    int param_count;
    const char **params;
    Token *body; /* the replacement list, ending in NULL */
    struct Macro *next;
} Macro;

/* One open #if, #ifdef or #ifndef. */
typedef struct Cond {
    const Token *at; /* the directive name, for "unterminated" errors */
    int taken;       /* a group of this conditional has been included */
    int in_else;
    struct Cond *next;
} Cond;

typedef struct Include {
    const char *path;
    Cond *outer; /* the conditional stack when the file was entered */
    struct Include *parent;
} Include;

typedef struct Pp {
    Arena *arena;
    Dialect dialect;
    const char *const *include_dirs;
    Macro *macros[MACRO_BUCKETS];
    Include *include;
    int include_depth;
    Cond *cond;
} Pp;

/* literal.c */
int literal_int(const Token *t, uint32_t *value, unsigned *flags);
int literal_char(const Token *t, uint32_t *value);
int literal_string(const Token *t, Buffer *bytes);
void literal_quote(Buffer *out, const char *bytes, int len);

/* macro.c */
Macro *macro_find(Pp *pp, const char *name);
void macro_define(Pp *pp, const Token *directive, Token *line);
void macro_undef(Pp *pp, const Token *directive, Token *line);
void macro_predefine(Pp *pp, const char *text, MacroKind kind);

/* macro_builtin.c */
void macro_init(Pp *pp, int isa, int keep_frames);
Token *macro_builtin(Pp *pp, const Macro *m, const Token *at);

/* hideset.c */
int hs_has(const HideSet *hs, const char *name);
HideSet *hs_add(Pp *pp, HideSet *hs, const char *name);
HideSet *hs_union(Pp *pp, HideSet *a, HideSet *b);
HideSet *hs_intersect(Pp *pp, const HideSet *a, const HideSet *b);

/* macro_expand.c */
Token *pp_copy(Pp *pp, const Token *t);
Token *pp_eof(Pp *pp, const Token *at);
int macro_expand(Pp *pp, Token **tok);
Token *macro_expand_all(Pp *pp, Token *list);

/* macro_paste.c */
Token *macro_stringize(Pp *pp, const Token *at, const Token *arg);
Token *macro_paste(Pp *pp, Token *left, const Token *right);

/* preproc_expr.c */
int pp_eval_if(Pp *pp, const Token *directive, Token *line);

/* preproc_include.c */
Token *pp_enter_file(Pp *pp, const char *path, Token *rest);
Token *pp_include(Pp *pp, const Token *directive, Token *line, Token *rest);
void pp_leave_file(Pp *pp);
void pp_apply_line(Pp *pp, const Token *directive, Token *line, Token *rest);

/* preproc_output.c */
TokenList *pp_finish(Pp *pp, Token *list, const char *path);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
