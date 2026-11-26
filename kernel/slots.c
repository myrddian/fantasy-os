#include "kernel.h"

/* The stack slots (spec/abi/kernel-v1.md#memory-map). Slot i is the data stack
 * 00E00000 + i·4000h and the return stack 00F00000 + i·4000h, 16 KiB each. A slot's limit is
 * its lowest address and its base the address 16 KiB above, and both stacks grow down. */

/* Builds a context in slot's stacks that starts at entry with the given IE, as a fresh context
 * of __builtin_switch_context: the return stack holds the one word entry, FP is RS_BASE and the
 * data stack is empty. entry must never return. */
void slots_fresh_context(uint32_t slot, void (*entry)(void), uint32_t ie, uint32_t *context)
{
    uint32_t ds_limit = DATA_SLOTS_START + slot * SLOT_SIZE;
    uint32_t rs_limit = RETURN_SLOTS_START + slot * SLOT_SIZE;
    uint32_t rs_base = rs_limit + SLOT_SIZE;

    if (slot >= SLOT_COUNT) {
        Panic("slots_fresh_context: no such slot");
    }
    *(uint32_t *)(rs_base - 4u) = (uint32_t)entry;
    context[CONTEXT_DSP] = ds_limit + SLOT_SIZE;
    context[CONTEXT_RSP] = rs_base - 4u;
    context[CONTEXT_FP] = rs_base;
    context[CONTEXT_DS_LIMIT] = ds_limit;
    context[CONTEXT_DS_BASE] = ds_limit + SLOT_SIZE;
    context[CONTEXT_RS_LIMIT] = rs_limit;
    context[CONTEXT_RS_BASE] = rs_base;
    context[CONTEXT_IE] = ie;
}
