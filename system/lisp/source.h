#ifndef CONS32_LISP_SOURCE_H
#define CONS32_LISP_SOURCE_H

#include "lisp.h"

struct LispSourceLocation {
    const char *path;
    uint32_t version, line, column;
    LispValue form;
};

typedef struct LispSourceRun {
    LispValue result;
    uint32_t version, forms, line, column;
    const char *stage;
} LispSourceRun;

bool lisp_read_located(LispWorld *, const char **, LispValue *, const char **start);
char *lisp_read_source_bytes(LispWorld *, const char *, uint32_t *version);
bool lisp_source_run(LispWorld *, const char *, bool seed, LispSourceRun *);

#endif
