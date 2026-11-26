#include "ast.h"

#include "diag.h"

/*
 * Whole-program checks after parsing (the per-expression checks run as the tree is built):
 * tentative definitions are completed (C99 6.9.2p2), and every object with storage must have
 * a complete type by then. A static function that is used must be defined (6.9p3).
 */

static void finish_object(Obj *obj, Arena *a)
{
    if (obj->has_init || !obj->is_defined) {
        return;
    }
    if (obj->type->kind == TY_ARRAY && obj->type->array_len < 0) {
        obj->type = type_array(a, obj->type->base, 1);
    }
    if (!type_is_complete(obj->type)) {
        char text[80] = "";

        type_describe(obj->type, text, (int)sizeof text);
        diag_error(obj->tok->file, obj->tok->line, obj->tok->col,
                   "variable has incomplete type '%s'", text);
    }
}

int sema_check(Program *p)
{
    static Arena arena;
    Obj *obj;

    for (obj = p->objects; obj != NULL; obj = obj->next) {
        if (!obj->is_function) {
            finish_object(obj, &arena);
        } else if (obj->linkage == LINK_INTERNAL && obj->is_used && obj->body == NULL) {
            diag_error(obj->tok->file, obj->tok->line, obj->tok->col,
                       "function '%s' is used but never defined", obj->name);
        }
    }
    return diag_count();
}
