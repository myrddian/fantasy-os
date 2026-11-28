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

static bool check_tail_entries(void)
{
    uint32_t code[] = {
        48, 12, 51, -12, 51, -8, 51, -4,
        1, 0, 15, 0, 49, 17,  /* A framed entry has a local branch to LEAVE. */
        4, 3, 1, 0, 14, 0    /* SWAP; DROP; LIT 0; JMP continue. */
    };
    const uint32_t entries[] = {0, 14u * 4u};
    uint32_t relocs[] = {11, MODULE_ADDRESS, 12u * 4u, 19, MODULE_BRIDGE, MODULE_BRIDGE_NEXT};
    ModuleView view = {0};
    view.code = (const uint8_t *)code;
    view.words = sizeof(code) / sizeof(code[0]);
    view.entries = (const uint8_t *)entries;
    view.entry_count = 2;
    view.relocs = (const uint8_t *)relocs;
    view.reloc_count = 2;
    view.literal_count = 1;
    if (!module_code_check(&view)) {
        return false;
    }
    relocs[2] = 14u * 4u;
    if (module_code_check(&view)) {
        return false;
    }
    relocs[2] = 12u * 4u;
    relocs[5] = MODULE_BRIDGE_CALL;
    if (module_code_check(&view)) {
        return false;
    }
    relocs[5] = 0u;
    if (module_code_check(&view)) {
        return false;
    }
    relocs[5] = MODULE_BRIDGE_NEXT;
    code[15] = 4;
    return !module_code_check(&view);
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
    if (!check_tail_entries()) {
        return 4;
    }
    cons32_puts("C32M tail entry validation passed.\n");
    return 0;
}
