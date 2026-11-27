#include "module.h"
#include "execution.h"

static LispValue read_global(LispWorld *world, const LispFrame *frame, LispValue name)
{
    return lisp_lookup(world, name, lisp_native_interpreted_env(world, frame));
}

static void write_global(LispWorld *world, LispFrame *frame, LispValue name, uint32_t slot)
{
    LispValue value = lisp_native_read_slot(world, frame, slot);
    if (world->error == NULL) {
        lisp_assign(world, name, lisp_native_interpreted_env(world, frame), value);
    }
}

static LispValue read_function(LispWorld *world, const LispFrame *frame, LispValue name)
{
    (void)frame;
    return lisp_function(world, name);
}

static LispValue return_list(LispWorld *world, LispFrame *frame, uint32_t slot)
{
    LispValue primary = lisp_native_read_slot(world, frame, slot);
    LispValue values = frame->values_slot == slot ? frame->values : LISP_UNBOUND;
    return lisp_values_list(world, primary, values);
}

static void primary_value(LispWorld *world, LispFrame *frame)
{
    (void)world;
    frame->values_slot = LISP_NO_SLOT;
    frame->values = LISP_UNBOUND;
}

static LispValue read_special(LispWorld *world, const LispFrame *frame, LispValue name)
{
    (void)frame;
    return lisp_lookup_dynamic(world, name);
}

static void write_special(LispWorld *world, const LispFrame *frame, LispValue name, uint32_t slot)
{
    LispValue value = lisp_native_read_slot(world, frame, slot);
    if (world->error == NULL) {
        lisp_assign_dynamic(world, name, value);
    }
}

static void bind_special(LispWorld *world, const LispFrame *frame, LispValue name, uint32_t slot)
{
    LispValue value = lisp_native_read_slot(world, frame, slot);
    if (world->error == NULL) {
        lisp_bind_dynamic(world, name, value);
    }
}

static void save_specials(LispWorld *world, LispFrame *frame, uint32_t slot)
{
    lisp_native_write_slot(world, frame, slot, world->specials);
}

static void restore_specials(LispWorld *world, LispFrame *frame, uint32_t slot)
{
    LispValue environment = lisp_native_read_slot(world, frame, slot);
    if (world->error == NULL) {
        lisp_store(world, &world->specials, environment);
    }
}

uint32_t module_bridge(uint32_t ordinal)
{
    switch (ordinal) {
    case 0:
        return (uint32_t)lisp_native_read_slot;
    case 1:
        return (uint32_t)lisp_native_write_slot;
    case 2:
        return (uint32_t)lisp_native_next;
    case 3:
        return (uint32_t)lisp_native_call;
    case 4:
        return (uint32_t)lisp_native_return;
    case 5:
        return (uint32_t)read_global;
    case 6:
        return (uint32_t)write_global;
    case 7:
        return (uint32_t)read_function;
    case 8:
        return (uint32_t)return_list;
    case 9:
        return (uint32_t)lisp_native_read_lexical;
    case 10:
        return (uint32_t)lisp_native_write_lexical;
    case 11:
        return (uint32_t)lisp_native_make_closure;
    case 12:
        return (uint32_t)primary_value;
    case 13:
        return (uint32_t)read_special;
    case 14:
        return (uint32_t)write_special;
    case 15:
        return (uint32_t)bind_special;
    case 16:
        return (uint32_t)save_specials;
    case 17:
        return (uint32_t)restore_specials;
    case 18:
        return (uint32_t)lisp_native_implicit_key;
    case 19:
        return (uint32_t)lisp_native_dolist_next;
    default:
        return 0;
    }
}
