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

void maze_while_step(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    if (frame->phase == 0) {
        LispValue condition, rest = frame->slots[0];
        if (!lisp_take(world, &rest, &condition)) {
            lisp_error(world, "program-error: %MAZE-WHILE expects a condition");
            return;
        }
        lisp_store(world, &frame->slots[0], rest);
        lisp_store(world, &frame->slots[2], condition);
    } else if (frame->phase == 1) {
        if (frame->value == LISP_NIL) {
            lisp_return_frame(world, process, LISP_NIL);
            return;
        }
        frame->phase = 2;
        LispFrame *body = lisp_push_frame(world, process, FRAME_SEQUENCE, LISP_FRAME_INLINE);
        if (body != NULL) {
            lisp_frame_begin(world, body, FRAME_SEQUENCE, frame->slots[0], frame->slots[1]);
        }
        return;
    }
    frame->phase = 1;
    lisp_push_eval(world, process, frame->slots[2], frame->slots[1]);
}
