#ifndef CONS32_KERNEL_CON_RECORD_H
#define CONS32_KERNEL_CON_RECORD_H

/* The console record (spec/abi/kernel-v6.md#the-console-record, ADR 0028 section 5): a copy of the
 * console table in RAM, which info-block word 15 points at, for the MCP host to read, and one
 * request slot the host writes while the machine is stopped. con_record.c keeps it. */

#include "vcon.h"

#define CON_RECORD_VERSION 1u
#define CON_RECORD_ENTRIES 64u /* one per console id, entry id - 1 */
#define CON_RECORD_EVENTS 16u
#define CON_KIND_FREE 0u
#define CON_KIND_TEXT 1u
#define CON_KIND_PIXEL 2u

/* One console. The fields that change rarely are copied here as they change. The cursor, the
 * ring's top and the change counter move with every character, so the entry holds their
 * addresses in the console object instead, for the host to read while the machine is stopped:
 * live points at three words, top, cursor x and cursor y, and changes at the change counter.
 * sequence is odd while the kernel writes the entry and even once it is whole. */
typedef struct ConRecordEntry {
    uint32_t kind;
    uint32_t owner; /* the task that made it, or FFFFFFFF for none */
    uint32_t width;
    uint32_t height;
    uint32_t grid;
    uint32_t live;    /* the address of VConsole.top, followed by cursor_x and cursor_y */
    uint32_t changes; /* the address of VConsole.changes */
    uint32_t shown;
    uint32_t surface;
    uint32_t surface_bytes;
    uint32_t sequence;
} ConRecordEntry;

/* The host's request: sequence moves to ask, and done follows it once the kernel took it. The
 * kernel then leaves the events it pushed in count, or FFFFFFFC (-4) for an id with no console. */
typedef struct ConRequest {
    uint32_t sequence;
    uint32_t done;
    uint32_t id;
    uint32_t count;
    uint32_t events[CON_RECORD_EVENTS];
} ConRequest;

typedef struct ConRecord {
    uint32_t version;
    uint32_t entries_count;
    uint32_t entry_bytes;
    ConRecordEntry entries[CON_RECORD_ENTRIES];
    ConRequest request;
} ConRecord;

/* Called with the lock held, but con_record_tick, which the timer tick calls. */
void con_record_init(void);
void con_record_update(int32_t id);
volatile ConRecord *con_record(void);

#endif
