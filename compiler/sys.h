#ifndef CONS32_COMPILER_SYS_H
#define CONS32_COMPILER_SYS_H

#include <stddef.h>

/*
 * The compiler's only door to the host. Every other compiler file stays inside the freestanding
 * subset, so the same sources can be built on CONS-32 against a different sys implementation.
 */

/* Returns the file's bytes in a malloc'd buffer with a NUL after the last byte, or NULL on error.
 * The caller releases it with free. *size excludes the terminator. */
char *sys_read_file(const char *path, size_t *size);

/* Writes size bytes to path, replacing it; the path "-" means standard output. data may be NULL
 * when size is 0. Returns 0 on success and nonzero on failure. */
int sys_write_file(const char *path, const void *data, size_t size);

/* Writes text to the diagnostic stream (standard error on the host), without adding a newline. */
void sys_diag(const char *text);

/* Returns the value of an environment variable, or NULL when it is unset. */
const char *sys_getenv(const char *name);

/* Ends the program with the given status. */
void sys_exit(int status);

#endif
