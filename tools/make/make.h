/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_MAKE_H
#define CONS32_MAKE_H

#include "buffer.h"

#include <stddef.h>

/*
 * make (spec/tools/make-v1.md). It reads a MAKEFILE of variables and rules, builds the requested
 * target's dependencies first and runs the commands of every out-of-date target. It is written
 * in the compiler's subset and reaches the host only through compiler/sys.h, so the same source
 * builds on the host and on CONS-32. Every error is fatal: make_fail reports it and exits 1.
 */

/* The fixed limits (spec/tools/make-v1.md#limits). Exceeding one is an error. */
#define MAKE_LINE_MAX 1024
#define MAKE_EXPANDED_MAX 4096
#define MAKE_VARS_MAX 64
#define MAKE_RULES_MAX 256
#define MAKE_TARGETS_MAX 256
#define MAKE_DEPS_MAX 128
#define MAKE_COMMANDS_MAX 32
#define MAKE_WORDS_MAX 128

typedef struct Var {
    char *name;
    char *value;
} Var;

/* One rule: its dependencies and its commands, each command expanded and not empty. */
typedef struct Rule {
    char **deps;
    int dep_count;
    char **commands;
    int command_count;
} Rule;

/* A target's progress through one run. */
#define TARGET_NEW 0
#define TARGET_VISITING 1
#define TARGET_DONE 2

typedef struct Target {
    char *name;
    int rule;
    int state;
    int out_of_date; /* decided when it is done */
} Target;

typedef struct Make {
    const char *file; /* the MAKEFILE's name, as given */
    int line;         /* the line being read, or 0 */
    Var vars[MAKE_VARS_MAX];
    int var_count;
    Rule rules[MAKE_RULES_MAX];
    int rule_count;
    Target targets[MAKE_TARGETS_MAX];
    int target_count;
    int path[MAKE_TARGETS_MAX]; /* the targets being built, outermost first */
    int depth;
    int commands_run;
} Make;

/* diag.c. make_fail writes "make: ", then "FILE: " or "FILE:LINE: " when m is reading a file,
 * then its NULL-terminated parts and a newline, and exits 1. Pass m as NULL for no position. */
void make_fail(const Make *m, const char *first, ...);
void make_print(const char *text);
void *make_alloc(size_t size);
char *make_copy(const char *text, size_t length);
/* Writes n in decimal into out, which holds at least 12 bytes. */
void make_decimal(int n, char *out);

/* words.c: splits text at runs of spaces and tabs into at most max malloc'd words in out.
 * Returns the count, or -1 when there are more than max. */
int words_split(const char *text, char **out, int max);
void words_free(char **words, int count);

/* vars.c */
int vars_name_ok(const char *name);
void vars_define(Make *m, const char *name, const char *value);
/* Appends text to out with $(NAME) and $$ expanded, within MAKE_EXPANDED_MAX bytes. */
void vars_expand(const Make *m, const char *text, Buffer *out);

/* parse.c */
void parse_file(Make *m, const char *text, size_t size);

/* graph.c */
int graph_find(const Make *m, const char *name);
void graph_add(Make *m, const char *name, int rule);
/* Builds name, the first rule's first target when NULL, and returns when it is done. */
void graph_make(Make *m, const char *name);

/* stamps.c */
int stamps_exists(const char *path);
/* Whether t, whose dependencies are done, is out of date. */
int stamps_out_of_date(const Make *m, const Target *t);

/* run.c: runs t's commands in order and stops make at the first that fails. */
void run_commands(Make *m, const Target *t);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
