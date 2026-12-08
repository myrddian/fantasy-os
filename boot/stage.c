/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "reloc.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "cons32.h"

/* The boot stage (spec/abi/elf-v1.md#the-kernel-object): the C32N v6 image that the host loads
 * at 0. It carries the kernel as one relocatable object (kernel_object.c, generated), places it
 * below the stack slots at the top of RAM, relocates it there and calls its __cc_entry on the
 * default stacks. The kernel never returns. On any failure it prints "boot: " and the reason and
 * halts with TOS 424F4F54, "BOOT". Elf validation frees its scratch before placement. */

#define BOOT_TOS 0x424F4F54u
#define STACKS_BYTES 0x00200000u
#define SYSTEM_HEAP_BYTES 0x00100000u
#define PAGE_BYTES 4096u
#define LAYOUT_NAMES 5u

extern uint32_t kernel_object_words[]; /* writable: reloc_resolve keeps addresses in place */
extern const uint32_t kernel_object_bytes;
extern char __heap_start[];

/* The names a kernel object may import, and their values once the kernel's place is known. */
static const char *const layout_names[LAYOUT_NAMES] = {
    "__kernel_start", "__bss_start", "__bss_end", "__heap_start", "__heap_end",
};

static uint32_t layout_values[LAYOUT_NAMES];

static uint32_t round_up(uint32_t value, uint32_t unit)
{
    return (value + unit - 1u) & ~(unit - 1u);
}

/* The index of a layout name, or LAYOUT_NAMES for any other name. */
static uint32_t layout_index(const char *name)
{
    uint32_t i = 0;

    while (i < LAYOUT_NAMES && strcmp(name, layout_names[i]) != 0) {
        i++;
    }
    return i;
}

/* The value of a layout name, or 0 for any other name. */
static uint32_t layout_value(const char *name, void *ctx)
{
    uint32_t i = layout_index(name);

    (void)ctx;
    return i < LAYOUT_NAMES ? layout_values[i] : 0;
}

/* The first undefined symbol that is not a layout name, or NULL. */
static const char *foreign_import(const ElfObject *object)
{
    ElfSymbol symbol;
    uint32_t i;

    for (i = object->first_global; i < object->symbol_count; i++) {
        elf_symbol(object, i, &symbol);
        if (symbol.section == ELF_SHN_UNDEF && layout_index(symbol.name) == LAYOUT_NAMES) {
            return symbol.name;
        }
    }
    return NULL;
}

/* Places the kernel below the stack slots of a RAM of ram bytes: text, data and BSS, then the
 * system heap, 8-byte aligned, all rounded up to whole pages. Returns the kernel's start, or 0
 * when it would not fit above the boot stage. */
static uint32_t place_kernel(const ElfObject *object, uint32_t ram)
{
    uint32_t image = reloc_image_size(object);
    uint32_t region;
    uint32_t start;

    if (ram < STACKS_BYTES + SYSTEM_HEAP_BYTES ||
        image == 0 || image > ram - STACKS_BYTES - SYSTEM_HEAP_BYTES) {
        return 0;
    }
    region = round_up(round_up(image, 8u) + SYSTEM_HEAP_BYTES, PAGE_BYTES);
    if (region > ram - STACKS_BYTES || ram - STACKS_BYTES - region < (uint32_t)__heap_start) {
        return 0;
    }
    start = ram - STACKS_BYTES - region;
    layout_values[0] = start;
    layout_values[1] = reloc_section_base(object, start, ELF_BSS);
    layout_values[2] = layout_values[1] + object->length[ELF_BSS];
    layout_values[3] = round_up(layout_values[2], 8u);
    layout_values[4] = layout_values[3] + SYSTEM_HEAP_BYTES;
    return start;
}

int main(void)
{
    ElfObject object;
    uint32_t ram = *CONS32_RAM_SIZE;
    uint32_t start;
    const char *name;
    int32_t result;
    uint32_t scratch_size = elf_scratch_bytes(kernel_object_bytes);
    uint8_t *scratch;

    cons32_console_init();
    CONS32_PALETTE[0] = 0x000000u;
    CONS32_PALETTE[7] = 0xAAAAAAu;
    Print("boot: validating kernel image\n");
    Print("boot: native ISA 6, %u MiB RAM, kernel ELF %u bytes\n", ram >> 20,
          kernel_object_bytes);
    scratch = malloc(scratch_size);
    if (scratch == NULL) {
        Print("boot: not enough memory to validate the kernel object\n");
        return (int)BOOT_TOS;
    }
    result = elf_parse((uint8_t *)(void *)kernel_object_words, kernel_object_bytes, &object, scratch,
                       scratch_size);
    free(scratch);
    if (result != 0) {
        Print("boot: the kernel object is not a program, error %d\n", result);
        return (int)BOOT_TOS;
    }
    name = foreign_import(&object);
    if (name != NULL) {
        Print("boot: undefined symbol %s\n", name);
        return (int)BOOT_TOS;
    }
    start = place_kernel(&object, ram);
    if (start == 0) {
        Print("boot: the kernel does not fit in %u bytes of RAM\n", ram);
        return (int)BOOT_TOS;
    }
    Print("boot: relocating kernel to %08x\n", start);
    reloc_place(&object, start);
    name = reloc_resolve(&object, start, &layout_value, NULL);
    if (name != NULL) {
        Print("boot: undefined symbol %s\n", name);
        return (int)BOOT_TOS;
    }
    reloc_apply(&object, start);
    Print("boot: transferring control to kernel\n");
    return ((int (*)(void))start)();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
