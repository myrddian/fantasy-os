#include "kernel.h"

#include "cons32.h"

/* Stopping the machine. Both calls disable interrupts first, so nothing runs after them. */

void __cc_halt(unsigned status); /* HALT with status as TOS, supplied by the code generator */

void kernel_halt(uint32_t tos)
{
    __builtin_di();
    __cc_halt(tos);
}

/* Prints "PANIC: message" and halts with TOS 50414E43. */
void Panic(uint8_t *message)
{
    __builtin_di();
    cons32_puts("PANIC: ");
    cons32_puts((const char *)message);
    cons32_putc('\n');
    __cc_halt(PANIC_TOS);
}
