#ifndef CONS32_COMPILER_BUFFER_H
#define CONS32_COMPILER_BUFFER_H

#include <stddef.h>

/* A growable byte buffer on the heap. data stays NUL-terminated after every append. */
typedef struct Buffer {
    char *data;
    size_t len;
    size_t cap;
} Buffer;

void buf_init(Buffer *b);
void buf_put(Buffer *b, const void *bytes, size_t size);
void buf_putc(Buffer *b, char c);
void buf_puts(Buffer *b, const char *s);
void buf_free(Buffer *b);

#endif
