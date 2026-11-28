#include "vcon.h"

#include <string.h>

/* Reading a console (spec/abi/kernel-v5.md#the-console-calls): ConCells and ConChanged, which any
 * task may call on any console. */

/* Copies console id's cells, row by row, each a CP437 byte and an attribute byte, into buf, up to
 * len bytes. Returns the grid's size in bytes, width x height x 2, or -4 for an id that names no
 * console or a buf whose bytes are not in RAM. Interrupts are off for each row on its own, so a
 * write between two rows can tear the copy; ConChanged has then moved. It is -4, too, when the
 * console is freed during the copy. A pending repaint is finished first, so the screen of a
 * shown console matches the copy when nothing writes it. */
int32_t ConCells(int32_t id, uint8_t *buf, uint32_t len)
{
    VConsole *c = NULL;
    uint32_t serial = 0;
    uint32_t size = 0;
    uint32_t row_bytes = 0;
    uint32_t done;
    int32_t y;

    vcon_settle();
    kernel_lock();
    c = vcon_get(id);
    if (c != NULL) {
        serial = c->serial;
        row_bytes = (uint32_t)(c->width * VCON_CELL_BYTES);
        size = row_bytes * (uint32_t)c->height;
    }
    kernel_unlock();
    len = len < size ? len : size;
    if (c == NULL || fs_check_buffer(buf, len) != 0) {
        return KERR_INVALID;
    }
    for (done = 0, y = 0; done < len; done += row_bytes, y++) {
        uint32_t n = len - done < row_bytes ? len - done : row_bytes;
        bool live;

        kernel_lock();
        live = vcon_get(id) == c && c->serial == serial;
        if (live) {
            memcpy(buf + done, vcon_row(c, y), n);
        }
        kernel_unlock();
        if (!live) {
            return KERR_INVALID;
        }
    }
    return (int32_t)size;
}

/* Console id's change counter, which every write to it bumps, modulo 2^32, or 0 for an id that
 * names no console. */
uint32_t ConChanged(int32_t id)
{
    VConsole *c = NULL;
    uint32_t changes = 0;

    kernel_lock();
    c = vcon_get(id);
    if (c != NULL) {
        changes = c->changes;
    }
    kernel_unlock();
    return changes;
}
