#include "sys.h"

#include <cons32.h>
#include <kernel.h>
#include <stdlib.h>
#include <string.h>

/*
 * The portability layer for the compiler's tools running as CONS-32 programs (ADR 0015): files
 * through the kernel's file calls, relative to the task's current directory, and the console for
 * standard output and diagnostics. Like sys_host.c it is the one file of its build that reaches
 * outside the compiler's library subset.
 */

char *sys_read_file(const char *path, size_t *size)
{
    int32_t length = FileSize(path);
    int32_t got;
    char *data;

    if (length < 0) {
        return NULL;
    }
    data = malloc((size_t)length + 1u);
    if (data == NULL) {
        return NULL;
    }
    got = FileRead(path, (uint8_t *)data, (uint32_t)length);
    if (got < 0) {
        free(data);
        return NULL;
    }
    /* A file that shrank since FileSize gives only its new bytes. */
    if (got < length) {
        length = got;
    }
    data[length] = '\0';
    *size = (size_t)length;
    return data;
}

int sys_write_file(const char *path, const void *data, size_t size)
{
    const char *bytes = data;
    size_t i;

    if (strcmp(path, "-") != 0) {
        return FileWrite(path, (uint8_t *)bytes, (uint32_t)size) != 0;
    }
    for (i = 0; i < size; i++) {
        cons32_putc(bytes[i]);
    }
    return 0;
}

void sys_diag(const char *text)
{
    Print("%s", text);
}

const char *sys_getenv(const char *name)
{
    (void)name;
    return NULL;
}

void sys_exit(int status)
{
    exit(status);
}
