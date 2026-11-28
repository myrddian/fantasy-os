#ifndef CONS32_HOST_LISP_PLATFORM_H
#define CONS32_HOST_LISP_PLATFORM_H

#include <stdint.h>

extern uint32_t lisp_host_ram_size;
#define CONS32_RAM_SIZE (&lisp_host_ram_size)

void cons32_putc(int32_t ch);
void cons32_puts(const char *text);
void Print(const char *format, ...);

#endif
