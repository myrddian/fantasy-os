/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "make.h"

#include <stdlib.h>
#include <string.h>

/* Reading the MAKEFILE: comments, definitions, rules and their commands, line by line
 * (spec/tools/make-v1.md#syntax). Lines are expanded as they are read. */

static int is_blank(char c)
{
    return c == ' ' || c == '\t';
}

/* text without its leading and trailing spaces and tabs, cut in place. */
static char *trim(char *text)
{
    size_t length;

    while (is_blank(*text)) {
        text++;
    }
    length = strlen(text);
    while (length > 0 && is_blank(text[length - 1u])) {
        length--;
    }
    text[length] = '\0';
    return text;
}

static void parse_variable(Make *m, char *line, char *equals)
{
    Buffer value;
    char *name;

    *equals = '\0';
    name = trim(line);
    if (!vars_name_ok(name)) {
        make_fail(m, "bad variable name '", name, "'", NULL);
    }
    buf_init(&value);
    vars_expand(m, trim(equals + 1), &value);
    vars_define(m, name, value.data == NULL ? "" : value.data);
    buf_free(&value);
}

/* A new rule with deps, the words after the colon. Returns its index. */
static int add_rule(Make *m, const char *deps)
{
    static char *words[MAKE_DEPS_MAX];
    Rule *rule;
    int count;

    if (m->rule_count == MAKE_RULES_MAX) {
        make_fail(m, "more than 256 rules", NULL);
    }
    count = words_split(deps, words, MAKE_DEPS_MAX);
    if (count < 0) {
        make_fail(m, "more than 128 dependencies", NULL);
    }
    rule = &m->rules[m->rule_count];
    rule->deps = make_alloc((size_t)count * sizeof *rule->deps);
    memcpy(rule->deps, words, (size_t)count * sizeof *rule->deps);
    rule->dep_count = count;
    rule->commands = NULL;
    rule->command_count = 0;
    m->rule_count++;
    return m->rule_count - 1;
}

static int parse_rule(Make *m, const char *line)
{
    static char *words[MAKE_TARGETS_MAX];
    Buffer text;
    char *colon;
    int count;
    int rule;
    int i;

    buf_init(&text);
    vars_expand(m, line, &text);
    colon = strchr(text.data, ':');
    *colon = '\0';
    count = words_split(text.data, words, MAKE_TARGETS_MAX);
    if (count < 0) {
        make_fail(m, "more than 256 targets", NULL);
    }
    if (count == 0) {
        make_fail(m, "rule without a target", NULL);
    }
    rule = add_rule(m, colon + 1);
    for (i = 0; i < count; i++) {
        graph_add(m, words[i], rule);
    }
    words_free(words, count);
    buf_free(&text);
    return rule;
}

/* A command of rule, stored with its words joined by single spaces. One that expands to no
 * words is dropped. */
static void parse_command(Make *m, const char *line, int rule)
{
    static char *words[MAKE_WORDS_MAX];
    Buffer text;
    Buffer joined;
    Rule *r;
    int count;
    int i;

    if (rule < 0) {
        make_fail(m, "command outside a rule", NULL);
    }
    buf_init(&text);
    vars_expand(m, line, &text);
    count = text.data == NULL ? 0 : words_split(text.data, words, MAKE_WORDS_MAX);
    buf_free(&text);
    if (count < 0) {
        make_fail(m, "more than 128 words", NULL);
    }
    if (count == 0) {
        return;
    }
    r = &m->rules[rule];
    if (r->command_count == MAKE_COMMANDS_MAX) {
        make_fail(m, "more than 32 commands", NULL);
    }
    buf_init(&joined);
    for (i = 0; i < count; i++) {
        buf_puts(&joined, i == 0 ? "" : " ");
        buf_puts(&joined, words[i]);
    }
    words_free(words, count);
    r->commands = realloc(r->commands, (size_t)(r->command_count + 1) * sizeof *r->commands);
    if (r->commands == NULL) {
        buf_out_of_memory();
    }
    r->commands[r->command_count] = joined.data;
    r->command_count++;
}

/* One line without its comment. rule is the rule that commands go to, or -1. */
static void parse_line(Make *m, char *line, int *rule)
{
    char *hash = strchr(line, '#');
    char *colon;
    char *equals;

    if (hash != NULL) {
        *hash = '\0';
    }
    if (*trim(line) == '\0') {
        return;
    }
    if (line[0] == '\t') {
        parse_command(m, line + 1, *rule);
        return;
    }
    /* After a rule, an indented line is meant as a command, but only a tab starts one. */
    if (line[0] == ' ' && *rule >= 0) {
        make_fail(m, "commands start with a tab", NULL);
    }
    line = trim(line);
    colon = strchr(line, ':');
    equals = strchr(line, '=');
    if (equals != NULL && (colon == NULL || equals < colon)) {
        parse_variable(m, line, equals);
        *rule = -1;
    } else if (colon != NULL) {
        *rule = parse_rule(m, line);
    } else {
        make_fail(m, "expected a rule or NAME = value", NULL);
    }
}

void parse_file(Make *m, const char *text, size_t size)
{
    static char line[MAKE_LINE_MAX + 1];
    size_t pos = 0;
    int rule = -1;

    m->line = 0;
    while (pos < size) {
        size_t end = pos;
        size_t length;

        while (end < size && text[end] != '\n') {
            end++;
        }
        m->line++;
        length = end - pos;
        if (length > 0 && text[end - 1u] == '\r') {
            length--;
        }
        if (length > MAKE_LINE_MAX) {
            make_fail(m, "line longer than 1024 bytes", NULL);
        }
        memcpy(line, text + pos, length);
        line[length] = '\0';
        parse_line(m, line, &rule);
        pos = end + 1u;
    }
    m->line = 0;
    if (m->target_count == 0) {
        make_fail(m, "no targets", NULL);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
