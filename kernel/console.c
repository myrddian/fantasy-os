#include "kernel.h"

/* The console exports (spec/abi/kernel-v1.md#exports). The console's cursor and attribute are
 * shared by every task, so each export holds interrupts off around the runtime call. A task that
 * traps inside one leaves nothing behind: the lock depth is its own and ends with it. */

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

int console_vprint(const char *fmt, va_list ap)
{
    int count;

    kernel_lock();
    count = cons32_vprint(fmt, ap);
    kernel_unlock();
    return count;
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

void console_putc(int c)
{
    kernel_lock();
    cons32_putc(c);
    kernel_unlock();
}

void console_puts(const char *s)
{
    kernel_lock();
    cons32_puts(s);
    kernel_unlock();
}

void console_set_attr(uint8_t attr)
{
    kernel_lock();
    cons32_set_attr(attr);
    kernel_unlock();
}
