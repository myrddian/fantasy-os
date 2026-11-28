#include "kernel.h"

#include "vcon.h"

/* The console exports (spec/abi/kernel-v5.md#console-output). Each writes the calling task's
 * console. The kernel links these in place of the runtime's compiler/runtime/console.c, so the
 * runtime's Print, cons32_print and cons32_vprint format into them too, a character at a time.
 * Interrupts are off only around each character's grid update, or a run of cons32_puts, never
 * across a whole Print: another task's output may come between two characters. A task that
 * traps inside one leaves nothing behind: the lock depth is its own and ends with it. */

#define PUTS_RUN 32u /* the characters cons32_puts writes under one lock */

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

/* Writes s a run at a time: the lock, the console lookup and the presenter are taken once for each
 * run of at most PUTS_RUN characters, and a run ends after a character that scrolls, so interrupts
 * stay off for at most one scroll. Each character is read with interrupts off, so a fault on a
 * bad string is taken inside the export, as before. */
void cons32_puts(const char *s)
{
    bool more = true;

    while (more) {
        VConsole *con;
        uint32_t n = 0;
        uint8_t c;

        kernel_lock();
        con = vcon_caller();
        while ((c = (uint8_t)*s) != '\0') {
            s++;
            n++;
            if (vcon_put(con, c) || n == PUTS_RUN) {
                break;
            }
        }
        more = c != '\0' && *s != '\0';
        vcon_present(con);
        kernel_unlock();
    }
}

void cons32_set_attr(uint8_t attr)
{
    kernel_lock();
    vcon_caller()->attr = attr;
    kernel_unlock();
}
