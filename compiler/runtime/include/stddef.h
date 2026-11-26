#ifndef CONS32_STDDEF_H
#define CONS32_STDDEF_H

typedef unsigned size_t;
typedef int ptrdiff_t;

#define NULL ((void *)0)
#define offsetof(type, member) ((size_t) & ((type *)0)->member)

#endif
