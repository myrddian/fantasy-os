/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"

#include "pipe.h"
#include "vcon.h"

/* The console exports (spec/abi/kernel-v5.md#console-output). Each writes the calling task's
 * console. The kernel links these in place of the runtime's compiler/runtime/console.c, and
 * formats Print, cons32_print and cons32_vprint with the runtime's cons32_vformat into a buffer
 * that it writes as cons32_puts writes a string. Interrupts are off only around each run of at
 * most RUN characters, which ends after a character that scrolls, never across a whole call:
 * another task's output may come between two runs. A scroll of the shown console repaints the
 * screen a row at a time after the run (vcon_settle), once for the whole call. A task that traps
 * inside one leaves nothing behind: the lock depth is its own and ends with it. */

/* The characters written under one lock. A character on the shown console costs about 170 clocks
 * under it, so a run of 16 and the timer tick that may be served as it ends, the longest of which
 * shows a console (about 3,800), stay within the 8,295-clock span limit (ruling G1-R23). */
#define RUN 16u

/* The standard 16-colour text palette (CGA/VGA) as RGB words. The boot palette is RGB332, in which
 * index 7 is nearly pure blue, so the kernel loads these into palette entries 0-15 at boot. */
static const uint32_t TEXT_PALETTE[16] = {
    0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
    0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF,
};

/* One MOVEW where the profile has it: the console keys load the palette with interrupts off
 * (console_switch.c), and a loop of single stores to the device path costs several times as
 * much. */
void console_palette_init(void)
{
    uint32_t left = 16;

#if __CONS32_PROFILE__
    left = __builtin_movew(CONS32_PALETTE, TEXT_PALETTE, 16);
#endif
    for (uint32_t i = 16 - left; i < 16; i++) {
        CONS32_PALETTE[i] = TEXT_PALETTE[i];
    }
}

/* Writes text[0..len) to the caller's console a run at a time. */
static void write_text(const char *text, int len)
{
    uint32_t left = (uint32_t)len;

    if (sched_running != NULL && sched_running->pipe_output != NULL) {
        pipe_write((const uint8_t *)text, left, false);
        return;
    }
    while (left > 0) {
        VConsole *con;
        uint32_t n;

        kernel_lock();
        con = vcon_write_target();
        n = vcon_write(con, (const uint8_t *)text, left < RUN ? left : RUN, false, NULL);
        kernel_unlock();
        text += n;
        left -= n;
    }
}

/* Formats into the caller's console, a buffer at a time. */
int console_vprint(const char *fmt, va_list ap)
{
    int count = cons32_vformat(&write_text, CONS32_FORMAT_BUFFER, fmt, ap);

    if (VCON_REPAINT_PENDING()) {
        vcon_settle();
    }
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

/* cons32_putc is in vcon_grid.c, beside the grid writes it inlines. */

/* Writes s a run at a time: the lock and the console lookup are taken once for each run of at
 * most RUN characters, and a run ends after a character that scrolls, so interrupts stay off
 * for at most one scroll of the grid. Each character is read with interrupts off, so a fault on
 * a bad string is taken inside the export, as before. */
void cons32_puts(const char *s)
{
    bool ended = false;

    if (sched_running != NULL && sched_running->pipe_output != NULL) {
        pipe_write((const uint8_t *)s, UINT32_MAX, true);
        return;
    }
    while (!ended) {
        VConsole *con;

        kernel_lock();
        con = vcon_write_target();
        s += vcon_write(con, (const uint8_t *)s, RUN, true, &ended);
        ended = ended || *s == '\0';
        kernel_unlock();
    }
    if (VCON_REPAINT_PENDING()) {
        vcon_settle();
    }
}

void cons32_set_attr(uint8_t attr)
{
    kernel_lock();
    vcon_caller()->attr = attr;
    kernel_unlock();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
