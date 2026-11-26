#ifndef CONS32_STDLIB_H
#define CONS32_STDLIB_H

#include <stddef.h>

/* The allocator does not detect misuse. Behavior is undefined, and the heap may be corrupted, for
 * a free or realloc of a pointer that malloc, calloc or realloc did not return, for a second
 * free of the same pointer, and for any use of a block after it is freed. free(NULL) and
 * realloc(NULL, n) are valid. malloc returns NULL when the heap (to 00BFFFFF) cannot hold the
 * request.
 *
 * Every function of this runtime is a strong symbol: a program that defines its own malloc,
 * strlen or any other runtime function is rejected with "redefinition ... (also defined by the
 * runtime)". */
void *malloc(size_t size);
void *calloc(size_t count, size_t size);
void *realloc(void *ptr, size_t size);
void free(void *ptr);

/* Both halt the machine and never return. abort leaves TOS 0xDEADBEEF, exit its status. */
void abort(void);
void exit(int status);

int abs(int x);

#endif
