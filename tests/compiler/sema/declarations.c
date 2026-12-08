/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

/* Declarations: typedefs, derived types, linkage and tentative definitions. */
typedef unsigned char byte;
typedef int (*binary_op)(int, int);
typedef struct node node;
struct node {
    node *next;
    const char *name;
    int value;
};

static int counter;
extern int counter;
extern int shared;
int shared = 3;
int tentative;
int tentative;
int unsized[];
extern const char banner[];
const char banner[] = "hello";
_Static_assert(sizeof banner == 6, "banner");

int add(int a, int b);
int add(int, int);
int add(int a, int b)
{
    return a + b;
}

static int twice(int x) { return x * 2; }

int (*pick(int which))(int, int)
{
    return which ? add : 0;
}

binary_op table[2] = { add, &add };
int (*const *pointer_to_table)(int, int) = table;
char *const *argv_like;
volatile unsigned long ticks;
unsigned short small;
signed char sc;
long int li;
short int si;
unsigned u;
_Bool flag;
void *opaque;
int matrix[2][3];
int (*row)[3] = matrix;
void takes_array(int a[], int b[static 4], const int n);
void takes_function(int f(int));
int no_prototype();

int use(void)
{
    node first = { 0, "first", 1 };
    node *p = &first;
    byte b = 255;
    binary_op op = add;
    int (*fp)(int, int) = pick(1);
    int local = twice(counter) + shared + tentative;

    (void)no_prototype(1, 2, 3);
    return op(p->value, b) + fp(1, 2) + (*op)(local, 0) + row[1][2];
}

int shadow = 1;

int shadowing(void)
{
    int shadow = 2;
    {
        char shadow = 3;
        _Static_assert(sizeof shadow == 1, "inner");
    }
    _Static_assert(sizeof shadow == 4, "outer");
    {
        typedef long shadow;
        shadow inner = 4;
        return (int)inner;
    }
}

void forward(void)
{
    extern int defined_later;
    int later(int);

    defined_later = later(defined_later);
}

int defined_later;
int later(int x) { return x; }

struct list { struct list *next; } *list_head;
union value { int i; char c[4]; } value_init = { 7 };
enum mode { OFF, ON } mode_now = ON;
const char *names[] = { "zero", "one", "two" };
_Static_assert(sizeof names / sizeof names[0] == 3, "names");

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
