/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_TYPE_H
#define CONS32_COMPILER_TYPE_H

#include "arena.h"
#include "token.h"

/*
 * C types on CONS-32: char is 1 byte and signed, short 2, int, long and pointers 4, _Bool 1.
 * long and int have the same width but stay distinct types, so long + unsigned int is
 * unsigned long (C99 6.3.1.8). Floating types, long long and VLAs never reach a Type.
 */

typedef enum TypeKind {
    TY_VOID,
    TY_BOOL,
    TY_CHAR, /* char, signed char and unsigned char (is_unsigned) */
    TY_SHORT,
    TY_INT,
    TY_LONG,
    TY_ENUM, /* an enumerated type: 4 bytes, signed, compatible with int */
    TY_PTR,
    TY_ARRAY,
    TY_FUNC,
    TY_STRUCT,
    TY_UNION
} TypeKind;

typedef struct Type Type;

typedef struct Member {
    const char *name;
    Type *type;
    const Token *tok;
    int offset; /* bytes from the start of the struct; 0 in a union */
    struct Member *next;
} Member;

typedef struct Param {
    const char *name; /* NULL when the declaration leaves it out */
    Type *type;       /* adjusted: array and function parameters are pointers */
    const Token *tok;
    struct Node *def_arg; /* HolyC32: the default argument, converted to type, or NULL */
    struct Param *next;
} Param;

/* The shared definition behind a struct, union or enum tag. Completing it updates every
 * qualified variant of the tag's type. */
typedef struct Record {
    const char *tag; /* NULL for an anonymous tag */
    int unit;        /* the translation unit that declared it */
    int complete;
    Member *fields;
    int comparing;   /* set while checking compatibility, which may recurse through pointers */
    Type *variants;
} Record;

/* The kinds of volatile in Type.is_volatile (docs/adr/0035-value-model.md#source-tags). Each
 * makes every access a fresh read; they differ in what they document and, for __device, in that
 * accesses are never merged, dropped or reordered relative to each other. */
#define QUAL_VOLATILE 1u /* volatile */
#define QUAL_SHARED 2u   /* __shared: written by an interrupt handler or another task */
#define QUAL_DEVICE 4u   /* __device: a hardware register, and every HolyC32 device object */

struct Type {
    TypeKind kind;
    int size;  /* bytes; 0 for void, functions and incomplete types */
    int align; /* bytes; 1 when size is 0 */
    int is_unsigned;
    int is_const;
    int is_volatile; /* QUAL_* bits; any set makes the type volatile */
    Type *base;      /* TY_PTR: pointee; TY_ARRAY: element; TY_FUNC: return type */
    int array_len;   /* TY_ARRAY: element count, or -1 when unknown */
    Member *fields;  /* TY_STRUCT and TY_UNION: members in declaration order */
    Param *params;   /* TY_FUNC: parameters in order */
    int param_count; /* TY_FUNC */
    int is_variadic; /* TY_FUNC: the parameter list ends with ... */
    int is_prototype; /* TY_FUNC: 0 for an empty () list, which accepts any arguments */
    Record *record;  /* TY_STRUCT, TY_UNION and TY_ENUM */
    Type *origin;    /* the unqualified type this one qualifies, or NULL */
    Type *next_variant;
};

extern Type ty_void[1];
extern Type ty_bool[1];
extern Type ty_char[1];
extern Type ty_uchar[1];
extern Type ty_short[1];
extern Type ty_ushort[1];
extern Type ty_int[1];
extern Type ty_uint[1];
extern Type ty_long[1];
extern Type ty_ulong[1];
/* The result type of sizeof (size_t) and of pointer subtraction (ptrdiff_t). */
#define TY_SIZE ty_uint
#define TY_PTRDIFF ty_int

Type *type_pointer(Arena *a, Type *base);
Type *type_array(Arena *a, Type *element, int len);
Type *type_function(Arena *a, Type *ret);
Type *type_record(Arena *a, TypeKind kind, Record *r);
Type *type_enum(Arena *a, Record *r);
/* Returns t with the given qualifiers added. */
Type *type_qualify(Arena *a, Type *t, int is_const, int is_volatile);
/* Returns t without top-level qualifiers. */
Type *type_unqualified(Type *t);
void type_complete_record(Record *r, Member *fields, int size, int align);

int type_is_integer(const Type *t);
int type_is_scalar(const Type *t);
int type_has_volatile_storage(const Type *t);
int type_is_record(const Type *t);
int type_is_complete(const Type *t);
int type_is_char_array(const Type *t);
/* The integer conversion rank of C99 6.3.1.1. */
int type_rank(const Type *t);
/* The integer promotions: types narrower than int, and enums, become int. */
Type *type_promote(Type *t);
/* The usual arithmetic conversions applied to two promoted integer types. */
Type *type_common(Type *a, Type *b);
/* Compatibility (C99 6.2.7), qualifiers included. Struct, union and enum types of different
 * translation units are compatible when their tags and members match. */
int type_compatible(const Type *a, const Type *b);
/* Two struct or union types, ignoring qualifiers, are the same type for assignment. */
int type_same_record(const Type *a, const Type *b);
/* The composite of two compatible types: a known array length or a prototype wins. */
Type *type_composite(Arena *a, Type *x, Type *y);
/* Appends a readable spelling such as "struct point" or "int *" to out (at most cap bytes). */
void type_describe(const Type *t, char *out, int cap);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
