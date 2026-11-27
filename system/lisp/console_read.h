#ifndef CONS32_LISP_CONSOLE_READ_H
#define CONS32_LISP_CONSOLE_READ_H

#include "execution.h"

void lisp_read_primitive(LispWorld *, LispProcess *, LispFrame *, LispValue args);
void lisp_read_step(LispWorld *, LispProcess *, LispFrame *);

#endif
