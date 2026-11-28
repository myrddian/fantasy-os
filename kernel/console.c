#include "kernel.h"

#include "vcon.h"

/* The console exports (spec/abi/kernel-v5.md#console-output). Each writes the calling task's
 * console. The kernel links these in place of the runtime's compiler/runtime/console.c, so the
 * runtime's Print, cons32_print and cons32_vprint format into them too. Interrupts are off only
 * around each character's grid update, never across a whole Print: another task's output may
 * come between two characters. A task that traps inside one leaves nothing behind: the lock
 * depth is its own and ends with it. */

/* The standard 16-colour text palette (CGA/VGA) as RGB words. The boot palette is RGB332, in which
 * index 7 is nearly pure blue, so the kernel loads these into palette entries 0-15 at boot. */
static const uint32_t TEXT_PALETTE[16] = {
    0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
    0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF,
};

void console_palette_init(void)
{
    int i;

    for (i = 0; i < 16; i++) {
        CONS32_PALETTE[i] = TEXT_PALETTE[i];
    }
}

/* Formats into the caller's console through cons32_putc. */
int console_vprint(const char *fmt, va_list ap)
{
    return cons32_vprint(fmt, ap);
}

int console_print(const char *fmt, ...)
{
    va_list ap;
    int count;

    va_start(ap, fmt);
    count = console_vprint(fmt, ap);
    va_end(ap);
    return count;
}

void cons32_putc(int c)
{
    VConsole *con;

    kernel_lock();
    con = vcon_caller();
    vcon_put(con, (uint8_t)c);
    vcon_present(con);
    kernel_unlock();
}

/* Reads each character with interrupts off, so a fault on a bad string is taken inside the
 * export, as before. */
void cons32_puts(const char *s)
{
    for (;;) {
        VConsole *con;
        uint8_t c;

        kernel_lock();
        c = (uint8_t)*s;
        if (c == '\0') {
            kernel_unlock();
            return;
        }
        con = vcon_caller();
        vcon_put(con, c);
        vcon_present(con);
        kernel_unlock();
        s++;
    }
}

void cons32_set_attr(uint8_t attr)
{
    kernel_lock();
    vcon_caller()->attr = attr;
    kernel_unlock();
}
