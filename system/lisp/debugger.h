#ifndef CONS32_LISP_DEBUGGER_H
#define CONS32_LISP_DEBUGGER_H

#include "execution.h"

void lisp_debug_break(LispWorld *, LispProcess *, bool (*read_line)(char *));

#endif
