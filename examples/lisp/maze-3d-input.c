#include "execution.h"

#include <kernel.h>

LispValue maze_key(LispWorld *world, const char *name, LispValue args)
{
    (void)name;
    LispValue wait;
    if (!lisp_take(world, &args, &wait) || args != LISP_NIL) {
        return lisp_error(world, "program-error: %MAZE-KEY expects a wait flag");
    }
    if (wait == LISP_NIL && !KeyAvail()) {
        return LISP_NIL;
    }
    return lisp_fixnum(GetChar());
}
