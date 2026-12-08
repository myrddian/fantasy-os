/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_PARSE_INIT_H
#define CONS32_COMPILER_PARSE_INIT_H

/* Shared state of parse_init.c and parse_init_list.c. */

#include "parse.h"

typedef struct InitCtx {
    Parser *ps;
    InitItem **tail;
    Type *open;   /* the outermost array when its length comes from the initializer */
    int open_len; /* elements of open seen so far */
} InitCtx;

InitItem *init_add_item(InitCtx *c, int offset, Type *t, Node *expr);
int init_is_aggregate(const Type *t);
int init_is_designator(const Token *t);
void init_skip_value(InitCtx *c);
/* Parses the initializer of one object of type t at offset bytes. */
void init_value(InitCtx *c, Type *t, int offset);
/* Fills the elements of the aggregate t from index on. A braced list runs to its '}'; an
 * elided one stops when t is full or a designator belongs to an outer level. first is 0
 * when an element was already read and a ',' comes next. */
void init_fill(InitCtx *c, Type *t, int offset, int index, int braced, int first);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
