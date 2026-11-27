#include <cons32.h>

#include "module.h"

static LispWorld world;

static bool read_scalar(uint32_t scalar, bool valid)
{
    const uint32_t payload[] = {
        MODULE_OBJECT, 1u,       /* One root referring to a string. */
        1u,                      /* One record. */
        1u, LISP_STRING, 8u,     /* ID, kind, payload bytes. */
        1u, scalar,              /* One scalar, stored as a raw u32. */
    };
    ModuleView view = {0};
    view.payload = (const uint8_t *)payload;
    view.payload_size = sizeof(payload);
    view.literal_count = 1;

    LispValue value = LISP_NIL;
    bool accepted = module_literals_read(&world, &view, &value);
    if (accepted != valid) {
        return false;
    }
    if (!accepted) {
        return value == LISP_NIL;
    }
    const LispValue *text = lisp_object(&world, value, LISP_STRING);
    return text != NULL && text[0] == 1u && text[1] == scalar;
}

int main(void)
{
    if (!lisp_init_with_pages(&world, 4u)) {
        return 1;
    }
    if (!read_scalar(0x41u, true) || !read_scalar(0xd7ffu, true) ||
        !read_scalar(0xe000u, true) || !read_scalar(0x10ffffu, true)) {
        return 2;
    }
    if (!read_scalar(0xd800u, false) || !read_scalar(0xdfffu, false) ||
        !read_scalar(0x110000u, false) || !read_scalar(0x04000041u, false)) {
        return 3;
    }
    cons32_puts("C32M string scalar validation passed.\n");
    return 0;
}
