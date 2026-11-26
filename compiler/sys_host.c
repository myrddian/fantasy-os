#include "sys.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define READ_CHUNK 4096u

char *sys_read_file(const char *path, size_t *size)
{
    FILE *file = fopen(path, "rb");
    char *data = NULL;
    size_t used = 0;
    size_t capacity = 0;

    if (file == NULL) {
        return NULL;
    }
    for (;;) {
        char *grown;
        size_t got;

        if (capacity - used < READ_CHUNK + 1u) {
            capacity += capacity + READ_CHUNK + 1u;
            grown = realloc(data, capacity);
            if (grown == NULL) {
                free(data);
                fclose(file);
                return NULL;
            }
            data = grown;
        }
        got = fread(data + used, 1, capacity - used - 1u, file);
        used += got;
        if (got == 0) {
            break;
        }
    }
    if (ferror(file)) {
        free(data);
        fclose(file);
        return NULL;
    }
    fclose(file);
    data[used] = '\0';
    *size = used;
    return data;
}

int sys_write_file(const char *path, const void *data, size_t size)
{
    int to_stdout = strcmp(path, "-") == 0;
    FILE *file = to_stdout ? stdout : fopen(path, "wb");
    int failed;

    if (file == NULL) {
        return 1;
    }
    failed = size != 0 && fwrite(data, 1, size, file) != size;
    if ((to_stdout ? fflush(file) : fclose(file)) != 0) {
        failed = 1;
    }
    return failed;
}

void sys_diag(const char *text)
{
    fputs(text, stderr);
}

void sys_exit(int status)
{
    exit(status);
}

const char *sys_getenv(const char *name)
{
    return getenv(name);
}
