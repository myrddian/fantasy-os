#include "kernel.h"

/* The console exports (spec/abi/kernel-v1.md#exports). The console's cursor and attribute are
 * shared by every task, so each export holds interrupts off around the runtime call. A task that
 * traps inside one leaves nothing behind: the lock depth is its own and ends with it. */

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
