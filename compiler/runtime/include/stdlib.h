#ifndef CONS32_STDLIB_H
#define CONS32_STDLIB_H

#include <stddef.h>

void *malloc(size_t size);
void *calloc(size_t count, size_t size);
void *realloc(void *ptr, size_t size);
void free(void *ptr);

/* Both halt the machine and never return. abort leaves TOS 0xDEADBEEF, exit its status. */
void abort(void);
void exit(int status);

int abs(int x);

#endif
